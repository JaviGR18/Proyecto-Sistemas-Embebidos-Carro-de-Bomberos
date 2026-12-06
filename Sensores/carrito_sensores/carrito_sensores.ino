#include <BLEDevice.h>   // Bluetooth BLE (para la app del celular)
#include <BLEServer.h>
#include <BLEUtils.h>
#include <BLE2902.h>     // Permite que la app reciba notificaciones
#include <WiFi.h>        // Necesario para activar ESP-NOW
#include <esp_now.h>     // Comunicación directa con la ESP32 de la bomba
#include <DHT.h>         // Sensor de temperatura y humedad

// Pines del puente H 
#define IN1 22  // Motor A (Izquierdo)
#define IN2 23
#define IN3 18  // Motor B (Derecho)
#define IN4 19

//Pines de sensores 
#define PIN_DHT    4    // DHT11 (TEM)
#define PIN_FLAMA  27   // Flama D0: HIGH = flama detectada (en tu módulo)
#define PIN_MQ2    35   // MQ-2 AO, con divisor de voltaje (10k / 20k)
#define UMBRAL_GAS 800  // Si el gas pasa de este valor se marca como humo (aire limpio ~350)

#define NOMBRE_BLE "Carrito_ESP32"   // Nombre que aparece en la app

// Velocidad del carrito
int velocidad = 100;          // Velocidad base (PWM 0 a 255)
const int VEL_MIN = 60;   
const int VEL_MAX = 255;     

// Compensación por motor para que el carrito vaya recto
float compIzq = 1.1;
float compDer = 1.0;

// Empujón de arranque para vencer la fricción
const int VEL_ARRANQUE = 150; // Fuerza del empujón
const int MS_ARRANQUE  = 40;  // Duración del empujón en ms
// -----------------------------------------------------

// UUIDs BLE: HM-10 y Nordic UART (para que la app los reconozca)
#define SERVICE_UUID_HM10 "0000ffe0-0000-1000-8000-00805f9b34fb"
#define CHAR_UUID_HM10    "0000ffe1-0000-1000-8000-00805f9b34fb"

#define SERVICE_UUID_NUS  "6E400001-B5A3-F393-E0A9-E50E24DCCA9E"
#define CHAR_UUID_NUS_RX  "6E400002-B5A3-F393-E0A9-E50E24DCCA9E"  // la app escribe 
#define CHAR_UUID_NUS_TX  "6E400003-B5A3-F393-E0A9-E50E24DCCA9E"  // el carrito manda datos 

//Variables globales 
BLEServer* pServer = nullptr;
BLECharacteristic* pCharTx = nullptr;   // NUS TX (envía datos a la app)
BLECharacteristic* pCharHM = nullptr;   // HM-10 (envía datos a la app)
bool bleConectado = false;              // true si hay un celular conectado
bool enMovimiento = false;              // para dar el empujón solo al arrancar

//  SENSORES + ESP-NOW 
DHT dht(PIN_DHT, DHT11);                                // Objeto del sensor DHT11
uint8_t broadcast[] = {0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF};  // Dirección "a todos" (sin MAC específica)

// Estructura de datos de los sensores
typedef struct {
  float temp;    // Temperatura °C
  float hum;     // Humedad %
  int   gas;     // Lectura del MQ-2 (0 a 4095)
  bool  flama;   // true si hay fuego
} Datos;
Datos d = {0, 0, 0, false};   // Variable que guarda las últimas lecturas

// Prepara sensores y ESP-NOW
void setupSensores() {
  pinMode(PIN_FLAMA, INPUT);   // Pin del sensor de flama como entrada
  dht.begin();                 // Inicia el DHT11

  WiFi.mode(WIFI_STA);         // Modo WiFi para ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Error ESP-NOW");
    return;
  }
  // Registra la dirección broadcast como destino
  esp_now_peer_info_t peer = {};
  memcpy(peer.peer_addr, broadcast, 6);
  peer.channel = 0;
  peer.encrypt = false;
  esp_now_add_peer(&peer);
}

// Lee los sensores y manda los datos (bomba, celular y monitor serial)
void leerYEnviar() {
  static unsigned long tSensores = 0;   // Lee los sensores
  static unsigned long tDHT = 0;        //  lee el DHT11

  if (millis() - tSensores < 500) return;   // Solo cada 500 ms, sin bloquear el carrito
  tSensores = millis();

  // DHT11:se conserva el último valor válido
  if (millis() - tDHT >= 2000) {
    tDHT = millis();
    float t = dht.readTemperature();
    float h = dht.readHumidity();
    if (!isnan(t)) d.temp = t;
    if (!isnan(h)) d.hum  = h;
  }

  d.gas   = analogRead(PIN_MQ2);                  // Lee el nivel de humo/gas
  d.flama = (digitalRead(PIN_FLAMA) == HIGH);     // Detecta la flma

  // Manda los datos a la ESP32 de la bomba
  esp_now_send(broadcast, (uint8_t*)&d, sizeof(d));

  // 2) Manda los datos al celular por BLE 
  if (bleConectado) {
    // Mensaje corto 
    // Formato: T25,H40,G300,F0
    char msg[24];
    snprintf(msg, sizeof(msg), "T%d,H%d,G%d,F%d\n", (int)d.temp, (int)d.hum, d.gas, d.flama ? 1 : 0);
    if (pCharTx) {   // NUS
      pCharTx->setValue((uint8_t*)msg, strlen(msg));
      pCharTx->notify();
    }
    if (pCharHM) {   // HM-10 (FFE1)
      pCharHM->setValue((uint8_t*)msg, strlen(msg));
      pCharHM->notify();
    }
  }

  // Muestra las lecturas en el Monitor Serial 
  Serial.printf("Temp:%.1fC  Hum:%.1f%%  Gas:%d%s  Flama:%s\n",
                d.temp, d.hum, d.gas,
                d.gas > UMBRAL_GAS ? " <-- HUMO" : "",
                d.flama ? "SI <-- FUEGO" : "no");
}

// Velocidad final de cada motor (velocidad base x compensación, entre 0 y 255)
int velIzq() { return constrain((int)(velocidad * compIzq), 0, 255); }
int velDer() { return constrain((int)(velocidad * compDer), 0, 255); }

// Funciones de movimiento con PWM

// Apaga los dos motores
void detener() {
  analogWrite(IN1, 0);
  analogWrite(IN2, 0);
  analogWrite(IN3, 0);
  analogWrite(IN4, 0);
  enMovimiento = false;
}

// Da un empujón corto si el carrito estaba detenido
void arrancarSiHaceFalta(bool izqEnIN1, bool derEnIN3) {
  if (enMovimiento) return;   // Si ya se mueve, no hace nada
  analogWrite(IN1, izqEnIN1 ? VEL_ARRANQUE : 0);
  analogWrite(IN2, izqEnIN1 ? 0 : VEL_ARRANQUE);
  analogWrite(IN3, derEnIN3 ? VEL_ARRANQUE : 0);
  analogWrite(IN4, derEnIN3 ? 0 : VEL_ARRANQUE);
  delay(MS_ARRANQUE);
  enMovimiento = true;
}

// Los dos motores en el mismo sentido
void adelante() {
  arrancarSiHaceFalta(false, false);
  analogWrite(IN1, 0);        analogWrite(IN2, velIzq());
  analogWrite(IN3, 0);        analogWrite(IN4, velDer());
}

// Los dos motores en sentido contrario al anterior
void atras() {
  arrancarSiHaceFalta(true, true);
  analogWrite(IN1, velIzq()); analogWrite(IN2, 0);
  analogWrite(IN3, velDer()); analogWrite(IN4, 0);
}

// Un motor en cada sentido: el carrito gira sobre su eje
void izquierda() {
  arrancarSiHaceFalta(true, false);
  analogWrite(IN1, velIzq()); analogWrite(IN2, 0);
  analogWrite(IN3, 0);        analogWrite(IN4, velDer());
}

void derecha() {
  arrancarSiHaceFalta(false, true);
  analogWrite(IN1, 0);        analogWrite(IN2, velIzq());
  analogWrite(IN3, velDer()); analogWrite(IN4, 0);
}

// Convierte la letra recibida de la app en una acción
void ejecutarComando(char cmd) {
  Serial.print("Comando recibido: ");
  Serial.println(cmd);

  switch (cmd) {
    case 'F': case 'f': case 'U': case '1': adelante();  break;   // Adelante
    case 'B': case 'b': case 'D': case '2': atras();     break;   // Atrás
    case 'L': case 'l': case '3':           izquierda(); break;   // Izquierda
    case 'R': case 'r': case '4':           derecha();   break;   // Derecha
    case 'S': case 's': case '0':           detener();   break;   // Parar

    case '+':   // Sube la velocidad
      velocidad = min(VEL_MAX, velocidad + 15);
      Serial.print("Velocidad subida a: ");
      Serial.println(velocidad);
      break;
    case '-':   // Baja la velocidad
      velocidad = max(VEL_MIN, velocidad - 15);
      Serial.print("Velocidad bajada a: ");
      Serial.println(velocidad);
      break;
    default:    // Cualquier otra letra se ignora
      break;
  }
}

// --- Callbacks BLE: se ejecutan solos al conectar/desconectar ---
class ServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer* server) override {
    bleConectado = true;
    Serial.println("Celular conectado por BLE.");
  }

  void onDisconnect(BLEServer* server) override {
    bleConectado = false;
    detener();   // Seguridad: si se pierde la conexión, el carrito se para
    Serial.println("Desconectado. Reiniciando visibilidad BLE...");
    server->startAdvertising();   // Vuelve a ser visible para reconectar
  }
};

// Se ejecuta cada vez que la app manda un dato al carrito
class RxCallbacks : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* pCharacteristic) override {
    uint8_t* data = pCharacteristic->getData();
    size_t len = pCharacteristic->getLength();
    if (len > 0) {
      ejecutarComando((char)data[0]);   // Usa el primer carácter como comando
    }
  }
};

void setup() {
  Serial.begin(115200);   // Monitor Serial a 115200

  // Pines del puente H como salida y motores parados
  pinMode(IN1, OUTPUT);
  pinMode(IN2, OUTPUT);
  pinMode(IN3, OUTPUT);
  pinMode(IN4, OUTPUT);
  detener();

  // Inicia BLE con el nombre del carrito
  BLEDevice::init(NOMBRE_BLE);
  pServer = BLEDevice::createServer();
  pServer->setCallbacks(new ServerCallbacks());

  RxCallbacks* rxCallbacks = new RxCallbacks();

  // Servicio HM-10: recibe comandos y envía datos
  BLEService* pServiceHM10 = pServer->createService(SERVICE_UUID_HM10);
  BLECharacteristic* pCharHM10 = pServiceHM10->createCharacteristic(
    CHAR_UUID_HM10,
    BLECharacteristic::PROPERTY_READ |
    BLECharacteristic::PROPERTY_WRITE |
    BLECharacteristic::PROPERTY_WRITE_NR |
    BLECharacteristic::PROPERTY_NOTIFY
  );
  pCharHM10->addDescriptor(new BLE2902());
  pCharHM10->setCallbacks(rxCallbacks);
  pCharHM = pCharHM10;   // Se guarda para poder enviar datos después
  pServiceHM10->start();

  // Servicio Nordic UART (NUS): RX recibe comandos, TX envía datos
  BLEService* pServiceNUS = pServer->createService(SERVICE_UUID_NUS);
  BLECharacteristic* pCharRx = pServiceNUS->createCharacteristic(
    CHAR_UUID_NUS_RX,
    BLECharacteristic::PROPERTY_WRITE |
    BLECharacteristic::PROPERTY_WRITE_NR
  );
  pCharRx->setCallbacks(rxCallbacks);

  pCharTx = pServiceNUS->createCharacteristic(
    CHAR_UUID_NUS_TX,
    BLECharacteristic::PROPERTY_NOTIFY
  );
  pCharTx->addDescriptor(new BLE2902());
  pServiceNUS->start();

  // Hace visible el carrito para que la app lo encuentre
  BLEAdvertising* pAdvertising = BLEDevice::getAdvertising();
  pAdvertising->addServiceUUID(SERVICE_UUID_HM10);
  pAdvertising->addServiceUUID(SERVICE_UUID_NUS);
  pAdvertising->setScanResponse(true);
  BLEDevice::startAdvertising();

  setupSensores();   // Sensores + ESP-NOW (después de iniciar BLE)

  Serial.println("Listo. El MQ-2 necesita ~60 s de calentamiento.");
}

void loop() {
  leerYEnviar();   // Lee sensores y manda datos 
  delay(20);       // Pequeña pausa; los comandos llegan por callbacks BLE
}
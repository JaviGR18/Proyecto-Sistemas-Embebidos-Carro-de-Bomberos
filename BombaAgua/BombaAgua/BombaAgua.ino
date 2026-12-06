#include <WiFi.h>      // activa ESP-NOW
#include <esp_now.h>   // Comunicación directa con la ESP32 del carrito

//  Pines
#define PIN_RELE 26      // GPIO 26 -> IN1 del relevador
#define RELE_ON  LOW     // Nivel que ACTIVA el relevador 
#define RELE_OFF HIGH    // Nivel que lo apaga 

#define MS_EXTRA 3000    // La bomba sigue 3 s después de la última flama vista

// Estructura de datos de los sensores
typedef struct {
  float temp;    // Temperatura °C
  float hum;     // Humedad %
  int   gas;     // Lectura del MQ-2 (0 a 4095)
  bool  flama;   // true si hay fuego
} Datos;
Datos d;           

unsigned long ultimaFlama = 0;   // estado final de la flama
bool bombaOn = false;            // Estado actual de la bomba

// Se ejecuta sola cada vez que llega un paquete del carrito
void onRecv(const esp_now_recv_info_t *info, const uint8_t *data, int len) {
  if (len != sizeof(d)) return;      // Ignora paquetes con tamaño distinto
  memcpy(&d, data, sizeof(d));       // Copia los datos recibidos
  if (d.flama) ultimaFlama = millis();   
}

void setup() {
  Serial.begin(115200);

  pinMode(PIN_RELE, OUTPUT);
  digitalWrite(PIN_RELE, RELE_OFF);   // La bomba inicia apagada

  WiFi.mode(WIFI_STA);                // Modo WiFi necesario para ESP-NOW
  if (esp_now_init() != ESP_OK) {
    Serial.println("Error ESP-NOW");
    return;
  }
  esp_now_register_recv_cb(onRecv);   // Registra la función que recibe datos

  Serial.println("Listo. Esperando datos del carrito...");
}

void loop() {
  // La bomba debe estar encendida si hubo flama hace menos de MS_EXTRA ms
  bool debeEncender = (ultimaFlama != 0) && (millis() - ultimaFlama < MS_EXTRA);

  // Enciende la bomba 
  if (debeEncender != bombaOn) {
    bombaOn = debeEncender;
    digitalWrite(PIN_RELE, bombaOn ? RELE_ON : RELE_OFF);
    Serial.println(bombaOn ? "BOMBA ON" : "BOMBA OFF");
  }

  // Imprime lo que llega del carrito
  static unsigned long t = 0;
  if (millis() - t >= 1000) {
    t = millis();
    Serial.printf("Temp:%.1f Hum:%.1f Gas:%d Flama:%s | Bomba:%s\n",
                  d.temp, d.hum, d.gas, d.flama ? "SI" : "no",
                  bombaOn ? "ON" : "OFF");
  }
}
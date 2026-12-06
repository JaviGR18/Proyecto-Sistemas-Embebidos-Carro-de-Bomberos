# Proyecto Sistemas Embebidos: Carro de Bomberos

Carrito controlado por Bluetooth (BLE) que detecta **flama, humo y temperatura**. Cuando detecta fuego, avisa de forma inalámbrica a una segunda placa que enciende una **bomba de agua**.

Se usan dos ESP32 que se comunican entre sí con **ESP-NOW** (sin router ni internet y sin necesidad de vincularlas).

## Cómo funciona

1. El celular maneja el carrito por BLE (app **BLE Controller**).
2. La ESP32 #1 lee los sensores cada 500 ms y envía los datos a la ESP32 #2 y al celular.
3. La ESP32 #2 enciende el relevador mientras haya flama y 3 segundos más. Si se pierde la señal, la bomba se apaga sola.

## Estructura del repositorio

| Carpeta | Placa | Qué hace |
|---|---|---|
| `Sensores/` | ESP32 #1 | Motores con PWM, comunicación BLE, lectura de DHT11, MQ-2 y sensor de flama, envío de datos por ESP-NOW |
| `BombaAgua/` | ESP32 #2 | Recibe los datos por ESP-NOW y controla el relevador de la bomba |

Cada carpeta es un sketch independiente de Arduino IDE. Se sube cada uno a su propia placa.

## Qué hace el código

### Sensores (ESP32 #1)

- **Movimiento:** recibe comandos por BLE y mueve los motores a través del puente H. Incluye un empujón de arranque, compensación entre motores y ajuste de velocidad. Si se pierde la conexión BLE, el carrito se detiene.
- **Sensores:** lee temperatura y humedad (DHT11, cada 2 s), humo o gas (MQ-2) y flama (sensor infrarrojo).
- **Comunicación:** manda un paquete con los datos por ESP-NOW a la bomba y una línea de texto al celular por BLE.
- **Monitor serial:** muestra las lecturas, con avisos de `HUMO` y `FUEGO`, para pruebas.

### BombaAgua (ESP32 #2)

- Escucha los paquetes del carrito por ESP-NOW.
- Si `flama = true`, activa el relevador y la bomba echa agua.
- La bomba se apaga 3 segundos después de la última flama detectada.

## App y comandos

App: **BLE Controller**. Dispositivo: `Carrito_ESP32`.

| Comando | Acción |
|---|---|
| `F` | Adelante |
| `B` | Atrás |
| `L` | Izquierda |
| `R` | Derecha |
| `S` | Detener |
| `+` / `-` | Subir / bajar velocidad |

El carrito envía por BLE cada 500 ms una línea como `T23,H49,G122,F0`:

| Letra | Significado |
|---|---|
| `T` | Temperatura en °C |
| `H` | Humedad en % |
| `G` | Humo/gas (0 a 4095) |
| `F` | Flama (0 = no, 1 = sí) |

## Hardware

- 2 × ESP32 DevKit
- Puente H y 2 motores (movimiento del carrito)
- Sensor de humo/gas **MQ-2**
- Sensor de flama (módulo infrarrojo con salida D0)
- Sensor **DHT11** (temperatura y humedad)
- Módulo de 2 relevadores 5V (HW-383)
- Regulador de voltaje step-down ajustable
- Mini bomba de agua sumergible (3-6V)
- Batería de 12V, power bank, diodo 1N4007 y 2 resistencias (10k y 20k)

## Conexiones

### ESP32 #1 (carrito)

| Componente | Pin del módulo | ESP32 |
|---|---|---|
| Puente H | IN1 / IN2 / IN3 / IN4 | GPIO 22 / 23 / 18 / 19 |
| DHT11 | S / + / - | GPIO 4 / 3.3V / GND |
| Flama | D0 / + / G | GPIO 27 / 3.3V / GND |
| MQ-2 | AO / VCC / GND | GPIO 35 (con divisor) / VIN (5V) / GND |

Divisor de voltaje del MQ-2 (baja 5V a unos 3.3V, que tolera la ESP32): del pin AO del sensor a una resistencia de 10k que llega al GPIO 35, y del GPIO 35 una resistencia de 20k a GND.

### ESP32 #2 (bomba)

| Relevador (K1) | Conexión |
|---|---|
| VCC / GND / IN1 | VIN (5V) / GND / GPIO 26 |
| COM (borne del medio) | OUT+ del regulador |
| NO (borne izquierdo) | Cable rojo de la bomba |
| NC (borne derecho) | Sin conectar |

Alimentación de la bomba: la batería de 12V entra al regulador (IN+ e IN-), ajustado a 5V. La salida OUT+ va al COM del relevador, el NO del relevador va al cable rojo de la bomba y el cable negro de la bomba va a OUT-. El GND de la ESP32 se une a OUT-.

- Ajustar el regulador a **5V** con multímetro antes de conectar la bomba.
- Poner un diodo **1N4007** en paralelo con la bomba, con la franja hacia el cable rojo.
- La ESP32 #2 se alimenta por USB con un power bank, aparte de la batería de 12V.
- El VCC del relevador va a 5V, **nunca** a los 12V.
- Todos los GND deben ir unidos.

## Configuración de Arduino IDE

- Placa: **ESP32 Dev Module** (core ESP32 3.x)
- `Sensores`: en *Tools → Partition Scheme*, elegir **Huge APP (3MB No OTA/1MB SPIFFS)**, porque BLE + WiFi no caben en el esquema por defecto
- `BombaAgua`: esquema por defecto
- Librerías: `DHT sensor library` y `Adafruit Unified Sensor` (Adafruit)

## Calibración

- **Flama:** ajustar el potenciómetro azul del módulo hasta que no se active sin fuego y sí reaccione con un encendedor a la distancia deseada. En este módulo la salida D0 está en `HIGH` cuando hay flama.
- **Humo:** `UMBRAL_GAS` debe quedar unos 300-400 por encima de la lectura en aire limpio. El MQ-2 necesita cerca de 1 minuto de calentamiento.
- **Relevador:** si funciona al revés, cambiar `RELE_ON` y `RELE_OFF` en el código de la bomba.

## Notas

- El sensor DHT11 mide la temperatura del aire, no la de la flama, por eso sube poco al acercar un encendedor.
- Probar la bomba siempre con agua, nunca en seco.
- Los motores se alimentan por el puente H con su propia batería, no desde la ESP32.

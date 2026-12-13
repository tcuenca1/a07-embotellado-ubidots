/*
  =============================================================================
  PROYECTO HEMI 2 — CASO A07: LÍNEA DE EMBOTELLADO AUTOMATIZADA (GRUPO 8)
  ESP32 REAL <-> UBIDOTS STEM (MQTT DIRECTO · SIN NODE-RED)
  =============================================================================
  Asignatura: Internet de las Cosas (IoT) — 6.º A Diurna (UTMACH · 2026-2)
  Plataforma: Ubidots STEM (industrial.api.ubidots.com:1883)

  Hardware real conectado (ESP32 38 pines, USB hacia abajo):
  - Potenciómetro 10 kΩ -> Pin 5  (GPIO 34, ADC1) : nivel_llenado (0-100 %)
                           Extremos a Pin 1 (3.3 V) y GND común (Pin 38)
  - Sensor DHT11        -> Pin 11 (GPIO 27)       : temperatura_ambiente, humedad_ambiente
                           VCC a Pin 1 (3.3 V), GND a GND común
  - Relé 5V + LED 220 Ω -> Pin 26 (GPIO 4)        : actuador cmd_linea + estado_linea_ack
                           IN del relé conectado ANTES de la resistencia de 220 Ω
                           Relé VCC a Pin 19 (Vin 5V), GND a GND común (Pin 38)

  Librerías requeridas en Arduino IDE:
  - PubSubClient (Nick O'Leary)
  - DHT sensor library (Adafruit) + Adafruit Unified Sensor
*/

#include <WiFi.h>
#include <PubSubClient.h>
#include <DHT.h>

// ===================== 1. CONFIGURACIÓN (EDITAR AQUÍ) =====================
const char* WIFI_SSID     = "TU_WIFI_SSID";             // Red Wi-Fi 2.4 GHz o Hotspot
const char* WIFI_PASS     = "TU_WIFI_PASSWORD";         // Contraseña Wi-Fi
const char* UBIDOTS_TOKEN = "BBFF-PEGA_AQUI_TU_TOKEN";  // Default Token de Ubidots STEM

const char* MQTT_BROKER   = "industrial.api.ubidots.com";
const int   MQTT_PORT     = 1883;
const char* DEVICE_LABEL  = "a07-embotellado";
const char* CLIENT_ID     = "esp32-a07-grupo8";

// Si tu módulo relé se activa con nivel BAJO (LOW), cambia a true.
// Nota: como el LED comparte GPIO 4 con IN del relé, con false ambos encienden en HIGH.
const bool RELE_ACTIVO_BAJO = false;

// ===================== 2. PINES HARDWARE REAL =====================
const int PIN_POT_NIVEL   = 34;  // Pin 5  (izq.) - ADC1 (compatible con Wi-Fi)
const int PIN_DHT         = 27;  // Pin 11 (izq.) - DHT11 DATA
const int PIN_ACTUADOR    = 4;   // Pin 26 (der.) - Relé IN (antes de R) + R 220 Ω + LED
const int PIN_LED_ONBOARD = 2;   // LED integrado del ESP32 (espejo de estado_linea_ack)

#define DHTTYPE DHT11
DHT dht(PIN_DHT, DHTTYPE);

// ===================== 3. TÓPICOS UBIDOTS =====================
char TOPIC_PUBLISH[96];
char TOPIC_SUB_LINEA[128];
char TOPIC_SUB_VEL[128];

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ===================== 4. VARIABLES DE PROCESO A07 =====================
bool   lineaActiva       = false;   // Controlada por Downlink cmd_linea
float  consignaVelocidad = 24.0;    // Controlada por Downlink cmd_velocidad (0-30 env/min)
float  velocidadActual   = 0.0;
float  nivelLlenado      = 0.0;     // Leído en vivo del potenciómetro 10 kΩ (0-100 %)
float  tempAmbiente      = 0.0;     // Leído del DHT11 (°C)
float  humAmbiente       = 0.0;     // Leído del DHT11 (%)
int    envasesContados   = 0;
int    envasesRechazados = 0;
int    estadoEstacion    = 0;       // 0:Paro, 1:Llenado, 2:Tapado, 3:Etiquetado
int    alarmaActiva      = 0;       // 1 si nivel < 85% o > 98% con línea activa

unsigned long lastTelemetryMs = 0;
unsigned long lastSensorMs    = 0;
unsigned long lastCycleMs     = 0;
unsigned long lastReconnectMs = 0;

const unsigned long TELEMETRY_INTERVAL_MS = 5000;  // 5 s para cuidar cuota 4,000 dots/día
const unsigned long SENSOR_INTERVAL_MS    = 2000;  // Lectura DHT11 + potenciómetro cada 2 s

// ===================== 5. CONTROL FÍSICO DE SALIDA =====================
void aplicarSalidaLinea(bool encender) {
  int nivelPin = encender ? (RELE_ACTIVO_BAJO ? LOW : HIGH)
                          : (RELE_ACTIVO_BAJO ? HIGH : LOW);
  digitalWrite(PIN_ACTUADOR, nivelPin);
  digitalWrite(PIN_LED_ONBOARD, encender ? HIGH : LOW);
}

// ===================== 6. LECTURA DE SENSORES FÍSICOS =====================
void leerSensores() {
  // Promedio de 8 muestras ADC1 para suavizar ruido del potenciómetro
  long sumaAdc = 0;
  for (int i = 0; i < 8; i++) {
    sumaAdc += analogRead(PIN_POT_NIVEL);
  }
  float adcPromedio = sumaAdc / 8.0;
  nivelLlenado = (adcPromedio / 4095.0) * 100.0;
  if (nivelLlenado < 0.0)   nivelLlenado = 0.0;
  if (nivelLlenado > 100.0) nivelLlenado = 100.0;

  // Lectura DHT11 (ignora NaN si falla una lectura puntual)
  float t = dht.readTemperature();
  float h = dht.readHumidity();
  if (!isnan(t)) tempAmbiente = t;
  if (!isnan(h)) humAmbiente  = h;

  // Evaluación local de alarma de nivel (rango aceptable: 85% - 98%)
  if (lineaActiva && (nivelLlenado < 85.0 || nivelLlenado > 98.0)) {
    alarmaActiva = 1;
  } else {
    alarmaActiva = 0;
  }
}

// ===================== 7. PUBLICACIÓN UPLINK (JSON EMPAQUETADO) =====================
void publicarTelemetria(const char* motivo) {
  if (!mqtt.connected()) return;

  // Publica 8 variables de telemetría + 2 de control (cmd_linea, cmd_velocidad) = 10 vars (límite Ubidots STEM)
  char payload[320];
  snprintf(
    payload, sizeof(payload),
    "{\"nivel_llenado\":%.1f,\"velocidad_linea\":%.1f,\"envases_contados\":%d,"
    "\"envases_rechazados\":%d,\"estado_estaciones\":%d,\"estado_linea_ack\":%d,"
    "\"temperatura_ambiente\":%.1f,\"humedad_ambiente\":%.1f}",
    nivelLlenado,
    velocidadActual,
    envasesContados,
    envasesRechazados,
    estadoEstacion,
    lineaActiva ? 1 : 0,
    tempAmbiente,
    humAmbiente
  );

  bool ok = mqtt.publish(TOPIC_PUBLISH, payload);
  Serial.printf("[UPLINK %s] %s -> %s\n", motivo, ok ? "OK" : "ERROR", payload);
}

// ===================== 8. RECEPCIÓN DOWNLINK (CALLBACK MQTT) =====================
void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (unsigned int i = 0; i < length; i++) {
    msg += (char)payload[i];
  }
  msg.trim();
  float val = msg.toFloat();

  Serial.printf("[DOWNLINK] Tópico: %s | Valor: %s\n", topic, msg.c_str());

  if (String(topic) == String(TOPIC_SUB_LINEA)) {
    lineaActiva = (val >= 0.5);
    aplicarSalidaLinea(lineaActiva);
    if (!lineaActiva) {
      estadoEstacion  = 0;
      velocidadActual = 0.0;
      alarmaActiva    = 0;
    } else {
      estadoEstacion  = 1;
      velocidadActual = consignaVelocidad;
    }
    Serial.printf("  -> Línea %s | Relé/LED actualizado | ACK enviado.\n",
                  lineaActiva ? "INICIADA (ON)" : "DETENIDA (OFF)");
    publicarTelemetria("ACK_CMD_LINEA");
  }
  else if (String(topic) == String(TOPIC_SUB_VEL)) {
    if (val < 0)  val = 0;
    if (val > 30) val = 30;
    consignaVelocidad = val;
    if (lineaActiva) {
      velocidadActual = consignaVelocidad;
    }
    Serial.printf("  -> Nueva consigna de velocidad: %.1f env/min\n", consignaVelocidad);
    publicarTelemetria("ACK_CMD_VELOCIDAD");
  }
}

// ===================== 9. CONEXIÓN WI-FI Y MQTT NO BLOQUEANTE =====================
void conectarWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  Serial.printf("\n[Wi-Fi] Conectando a %s", WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
  unsigned long t0 = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - t0 < 15000) {
    delay(300);
    Serial.print(".");
  }
  if (WiFi.status() == WL_CONNECTED) {
    Serial.printf("\n[Wi-Fi] Conectado! IP: %s\n", WiFi.localIP().toString().c_str());
  } else {
    Serial.println("\n[Wi-Fi] Sin conexión aún, reintentará automáticamente.");
  }
}

void reconectarMQTT() {
  if (WiFi.status() != WL_CONNECTED) {
    conectarWiFi();
    return;
  }
  if (millis() - lastReconnectMs < 4000) return;
  lastReconnectMs = millis();

  Serial.print("[MQTT] Conectando a Ubidots STEM... ");
  if (mqtt.connect(CLIENT_ID, UBIDOTS_TOKEN, "")) {
    Serial.println("CONECTADO!");
    mqtt.subscribe(TOPIC_SUB_LINEA);
    mqtt.subscribe(TOPIC_SUB_VEL);
    Serial.printf("[MQTT] Suscrito a:\n  - %s\n  - %s\n", TOPIC_SUB_LINEA, TOPIC_SUB_VEL);
    leerSensores();
    publicarTelemetria("INICIO_CONEXION");
  } else {
    Serial.printf("FALLÓ (rc=%d). Reintentando en 4 s...\n", mqtt.state());
  }
}

// ===================== 10. MÁQUINA DE ESTADOS A07 =====================
void actualizarProcesoA07() {
  if (!lineaActiva) {
    estadoEstacion  = 0;
    velocidadActual = 0.0;
    return;
  }

  unsigned long intervaloEstacion = (consignaVelocidad > 1.0)
                                    ? (unsigned long)(20000.0 / consignaVelocidad)
                                    : 4000;
  if (intervaloEstacion < 600) intervaloEstacion = 600;

  if (millis() - lastCycleMs >= intervaloEstacion) {
    lastCycleMs = millis();
    estadoEstacion++;
    if (estadoEstacion > 3) {
      estadoEstacion = 1;
      // Clasifica el envase según el nivel real leído del potenciómetro (85% - 98%)
      if (nivelLlenado < 85.0 || nivelLlenado > 98.0) {
        envasesRechazados++;
      } else {
        envasesContados++;
      }
    }
    velocidadActual = consignaVelocidad;
  }
}

// ===================== 11. COMANDOS POR MONITOR SERIE =====================
void leerComandosSerial() {
  while (Serial.available()) {
    char c = toupper(Serial.read());
    if (c == 'R') {
      envasesContados   = 0;
      envasesRechazados = 0;
      Serial.println("[TEST] Contadores reiniciados a 0.");
      publicarTelemetria("RESET_CONTADORES");
    } else if (c == 'S') {
      leerSensores();
      Serial.printf("[SENSORES] Nivel=%.1f%% | Temp=%.1f C | Hum=%.1f%% | Linea=%s\n",
                    nivelLlenado, tempAmbiente, humAmbiente, lineaActiva ? "ON" : "OFF");
    }
  }
}

// ===================== 12. SETUP Y LOOP =====================
void setup() {
  Serial.begin(115200);
  pinMode(PIN_ACTUADOR, OUTPUT);
  pinMode(PIN_LED_ONBOARD, OUTPUT);
  analogReadResolution(12); // 0 - 4095
  aplicarSalidaLinea(false);

  dht.begin();

  snprintf(TOPIC_PUBLISH,   sizeof(TOPIC_PUBLISH),   "/v1.6/devices/%s", DEVICE_LABEL);
  snprintf(TOPIC_SUB_LINEA, sizeof(TOPIC_SUB_LINEA), "/v1.6/devices/%s/cmd_linea/lv", DEVICE_LABEL);
  snprintf(TOPIC_SUB_VEL,   sizeof(TOPIC_SUB_VEL),   "/v1.6/devices/%s/cmd_velocidad/lv", DEVICE_LABEL);

  Serial.println("\n=== Grupo 8 | Caso A07 — ESP32 Real <-> Ubidots STEM ===");
  Serial.println("Pines: Pot 10k=GPIO34 (Pin 5) | DHT11=GPIO27 (Pin 11) | Rele+LED=GPIO4 (Pin 26)");
  Serial.println("Comandos Serie: [S] Ver sensores | [R] Reiniciar contadores");

  conectarWiFi();
  mqtt.setServer(MQTT_BROKER, MQTT_PORT);
  mqtt.setCallback(mqttCallback);
  mqtt.setBufferSize(512);
}

void loop() {
  if (!mqtt.connected()) {
    reconectarMQTT();
  } else {
    mqtt.loop();
  }

  leerComandosSerial();

  if (millis() - lastSensorMs >= SENSOR_INTERVAL_MS) {
    lastSensorMs = millis();
    leerSensores();
  }

  actualizarProcesoA07();

  if (millis() - lastTelemetryMs >= TELEMETRY_INTERVAL_MS) {
    lastTelemetryMs = millis();
    publicarTelemetria("PERIODICO_5S");
  }
}

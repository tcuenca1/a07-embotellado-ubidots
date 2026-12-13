/*
  =============================================================================
  PRUEBA DE CONCEPTO (PoC) — SEMANA 15: ESP32 REAL <-> UBIDOTS STEM (SIN NODE-RED)
  =============================================================================
  Asignatura: Internet de las Cosas (IoT) — 6.º A Diurna (UTMACH · 2026-2)
  Grupo 8:    Neyls Flores, Terry Cuenca, German Ordoñez, Juan Paladines
  Caso:       A07 — Línea de Embotellado Automatizada
  Plataforma: Ubidots STEM (MQTT directo: industrial.api.ubidots.com:1883)

  Requisitos en Arduino IDE:
  - Placa: ESP32 Dev Module
  - Librería: PubSubClient (por Nick O'Leary)

  Funcionalidad incluida para la demo en vivo:
  - UPLINK (cada 5 s, JSON empaquetado para cuidar la cuota de 4,000 dots/día):
      nivel_llenado, velocidad_linea, envases_contados, envases_rechazados,
      estado_estaciones (0..3) y estado_linea_ack (0/1).
  - DOWNLINK (suscripción exacta a .../lv):
      cmd_linea (Switch 0/1)     -> controla LED integrado GPIO 2 (y relé opcional)
      cmd_velocidad (Slider 0-30)-> ajusta consigna de velocidad en tiempo real
  - COMANDOS POR MONITOR SERIE (115200 baudios) para pruebas de falla en vivo:
      'F' -> Simula falla de nivel bajo (72%, dispara rechazo)
      'N' -> Restaura nivel normal (95%)
      'R' -> Reinicia contadores de envases
*/

#include <WiFi.h>
#include <PubSubClient.h>

// ===================== 1. CONFIGURACIÓN (EDITAR AQUÍ) =====================
const char* WIFI_SSID     = "TU_WIFI_SSID";          // Red Wi-Fi 2.4 GHz o Hotspot
const char* WIFI_PASS     = "TU_WIFI_PASSWORD";      // Contraseña Wi-Fi
const char* UBIDOTS_TOKEN = "BBFF-PEGA_AQUI_TU_TOKEN"; // Default Token de Ubidots STEM

const char* MQTT_BROKER   = "industrial.api.ubidots.com";
const int   MQTT_PORT     = 1883;
const char* DEVICE_LABEL  = "a07-embotellado";
const char* CLIENT_ID     = "esp32-a07-grupo8-poc";

// ===================== 2. PINES HARDWARE (BASE PoC) =====================
const int PIN_LED_LINEA   = 2;   // LED integrado del ESP32 (confirmación física de cmd_linea)
const int PIN_LED_ALARMA  = 17;  // Opcional en protoboard: LED rojo de alerta (si no hay, no afecta)

// ===================== 3. TÓPICOS UBIDOTS =====================
char TOPIC_PUBLISH[96];
char TOPIC_SUB_LINEA[128];
char TOPIC_SUB_VEL[128];

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ===================== 4. VARIABLES DE PROCESO A07 =====================
bool   lineaActiva       = false;   // Controlada por Downlink cmd_linea
float  consignaVelocidad = 24.0;    // Controlada por Downlink cmd_velocidad (nominal: 24 env/min)
float  velocidadActual   = 0.0;
float  nivelLlenado      = 95.0;
int    envasesContados   = 0;
int    envasesRechazados = 0;
int    estadoEstacion    = 0;       // 0:Paro, 1:Llenado, 2:Tapado, 3:Etiquetado
bool   modoFallaNivel    = false;

unsigned long lastTelemetryMs = 0;
unsigned long lastCycleMs     = 0;
unsigned long lastReconnectMs = 0;
const unsigned long TELEMETRY_INTERVAL_MS = 5000; // 5 s para cuidar 4,000 dots/día

// ===================== 5. PUBLICACIÓN UPLINK (JSON EMPAQUETADO) =====================
void publicarTelemetria(const char* motivo) {
  if (!mqtt.connected()) return;

  char payload[256];
  snprintf(
    payload, sizeof(payload),
    "{\"nivel_llenado\":%.1f,\"velocidad_linea\":%.1f,\"envases_contados\":%d,"
    "\"envases_rechazados\":%d,\"estado_estaciones\":%d,\"estado_linea_ack\":%d}",
    nivelLlenado,
    velocidadActual,
    envasesContados,
    envasesRechazados,
    estadoEstacion,
    lineaActiva ? 1 : 0
  );

  bool ok = mqtt.publish(TOPIC_PUBLISH, payload);
  Serial.printf("[UPLINK %s] %s -> %s\n", motivo, ok ? "OK" : "ERROR", payload);
}

// ===================== 6. RECEPCIÓN DOWNLINK (CALLBACK MQTT) =====================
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
    digitalWrite(PIN_LED_LINEA, lineaActiva ? HIGH : LOW);
    if (!lineaActiva) {
      estadoEstacion = 0;
      velocidadActual = 0.0;
    } else {
      estadoEstacion = 1;
      velocidadActual = consignaVelocidad;
    }
    Serial.printf("  -> Línea %s | ACK inmediato enviado a Ubidots.\n",
                  lineaActiva ? "INICIADA (ON)" : "DETENIDA (OFF)");
    publicarTelemetria("ACK_CMD_LINEA");
  }
  else if (String(topic) == String(TOPIC_SUB_VEL)) {
    if (val < 0) val = 0;
    if (val > 30) val = 30;
    consignaVelocidad = val;
    if (lineaActiva) {
      velocidadActual = consignaVelocidad;
    }
    Serial.printf("  -> Nueva consigna de velocidad: %.1f env/min\n", consignaVelocidad);
    publicarTelemetria("ACK_CMD_VELOCIDAD");
  }
}

// ===================== 7. CONEXIÓN WI-FI Y MQTT NO BLOQUEANTE =====================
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
    Serial.println("\n[Wi-Fi] No conectado aún, reintentará automáticamente.");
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
  // En Ubidots STEM: MQTT_USER = Token, MQTT_PASS = ""
  if (mqtt.connect(CLIENT_ID, UBIDOTS_TOKEN, "")) {
    Serial.println("CONECTADO!");
    mqtt.subscribe(TOPIC_SUB_LINEA);
    mqtt.subscribe(TOPIC_SUB_VEL);
    Serial.printf("[MQTT] Suscrito a:\n  - %s\n  - %s\n", TOPIC_SUB_LINEA, TOPIC_SUB_VEL);
    publicarTelemetria("INICIO_CONEXION");
  } else {
    Serial.printf("FALLÓ (rc=%d). Reintentando en 4 s...\n", mqtt.state());
  }
}

// ===================== 8. MÁQUINA DE ESTADOS A07 =====================
void actualizarProcesoA07() {
  if (!lineaActiva) {
    estadoEstacion = 0;
    velocidadActual = 0.0;
    digitalWrite(PIN_LED_ALARMA, LOW);
    return;
  }

  // Avanza de estación según consigna de velocidad
  unsigned long intervaloEstacion = (consignaVelocidad > 1.0)
                                    ? (unsigned long)(20000.0 / consignaVelocidad)
                                    : 4000;
  if (intervaloEstacion < 600) intervaloEstacion = 600;

  if (millis() - lastCycleMs >= intervaloEstacion) {
    lastCycleMs = millis();
    estadoEstacion++;
    if (estadoEstacion > 3) {
      estadoEstacion = 1;
      // Al completar un ciclo (Llenado -> Tapado -> Etiquetado):
      if (modoFallaNivel) {
        nivelLlenado = 72.0 + random(-2, 3); // Falla (< 85%)
        envasesRechazados++;
        digitalWrite(PIN_LED_ALARMA, HIGH);
      } else {
        nivelLlenado = 95.0 + random(-1, 2); // Nivel óptimo (~95%)
        envasesContados++;
        digitalWrite(PIN_LED_ALARMA, LOW);
      }
    }
    velocidadActual = consignaVelocidad;
  }
}

// ===================== 9. COMANDOS DE PRUEBA POR MONITOR SERIE =====================
void leerComandosSerial() {
  while (Serial.available()) {
    char c = toupper(Serial.read());
    if (c == 'F') {
      modoFallaNivel = true;
      nivelLlenado = 72.0;
      digitalWrite(PIN_LED_ALARMA, HIGH);
      Serial.println("[TEST] Falla de nivel BAJO activada (72%).");
      publicarTelemetria("FALLA_NIVEL");
    } else if (c == 'N') {
      modoFallaNivel = false;
      nivelLlenado = 95.0;
      digitalWrite(PIN_LED_ALARMA, LOW);
      Serial.println("[TEST] Nivel restaurado a operación NORMAL (95%).");
      publicarTelemetria("RECUPERACION");
    } else if (c == 'R') {
      envasesContados = 0;
      envasesRechazados = 0;
      Serial.println("[TEST] Contadores reiniciados a 0.");
      publicarTelemetria("RESET_CONTADORES");
    }
  }
}

// ===================== 10. SETUP Y LOOP =====================
void setup() {
  Serial.begin(115200);
  pinMode(PIN_LED_LINEA, OUTPUT);
  pinMode(PIN_LED_ALARMA, OUTPUT);
  digitalWrite(PIN_LED_LINEA, LOW);
  digitalWrite(PIN_LED_ALARMA, LOW);

  snprintf(TOPIC_PUBLISH,   sizeof(TOPIC_PUBLISH),   "/v1.6/devices/%s", DEVICE_LABEL);
  snprintf(TOPIC_SUB_LINEA, sizeof(TOPIC_SUB_LINEA), "/v1.6/devices/%s/cmd_linea/lv", DEVICE_LABEL);
  snprintf(TOPIC_SUB_VEL,   sizeof(TOPIC_SUB_VEL),   "/v1.6/devices/%s/cmd_velocidad/lv", DEVICE_LABEL);

  Serial.println("\n=== Grupo 8 | Caso A07 — PoC ESP32 <-> Ubidots STEM ===");
  Serial.println("Comandos Serie: [F] Simular falla nivel | [N] Normal | [R] Reset");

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
  actualizarProcesoA07();

  if (millis() - lastTelemetryMs >= TELEMETRY_INTERVAL_MS) {
    lastTelemetryMs = millis();
    publicarTelemetria("PERIODICO_5S");
  }
}

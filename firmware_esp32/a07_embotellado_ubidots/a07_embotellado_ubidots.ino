/*
  =============================================================================
  PROYECTO HEMI 2 — CASO A07: LÍNEA DE EMBOTELLADO AUTOMATIZADA (GRUPO 8)
  ESP32 REAL <-> UBIDOTS STEM (MQTT DIRECTO · SIN NODE-RED)
  =============================================================================
  Asignatura: Internet de las Cosas (IoT) — 6.º A Diurna (UTMACH · 2026-2)
  Plataforma: Ubidots STEM (industrial.api.ubidots.com:1883)

  Hardware real limpio (ESP32 38 pines, USB hacia abajo — SIN componentes extra):
  - Potenciómetro 10 kΩ -> Pin 5  (GPIO 34, ADC1) : nivel_llenado (0-100 %)
                           Extremos a Pin 1 (3.3 V) y GND común (Pin 38)
  - Pulsador 4 pines    -> Pin 7  (GPIO 32, INPUT_PULLUP) y GND común (Pin 38)
                           * Clic corto (< 2 s): Falla "Falta de tapas" (rechazo inmediato)
                           * Mantener >= 2 s   : Falla "Estación bloqueada" (paro físico del relé)
  - Relé 5V + LED 220 Ω -> Pin 26 (GPIO 4)        : Motor/Banda (cmd_linea + estado_linea_ack)
                           IN del relé conectado ANTES de la resistencia de 220 Ω
                           Relé VCC a Pin 19 (Vin 5V), GND a GND común (Pin 38)
  - LED azul integrado  -> GPIO 2 (en placa)      : Pulso visual del flujo de botellas
                           Parpadea al ritmo de cmd_velocidad (o rápido en atasco)

  Librería única requerida en Arduino IDE:
  - PubSubClient (por Nick O'Leary)
*/

#include <WiFi.h>
#include <PubSubClient.h>

// ===================== 1. CONFIGURACIÓN (EDITAR AQUÍ) =====================
const char* WIFI_SSID     = "TU_WIFI_SSID";             // Red Wi-Fi 2.4 GHz o Hotspot
const char* WIFI_PASS     = "TU_WIFI_PASSWORD";         // Contraseña Wi-Fi
const char* UBIDOTS_TOKEN = "BBFF-PEGA_AQUI_TU_TOKEN";  // Default Token de Ubidots STEM

const char* MQTT_BROKER   = "industrial.api.ubidots.com";
const int   MQTT_PORT     = 1883;
const char* DEVICE_LABEL  = "a07-embotellado";
const char* CLIENT_ID     = "esp32-a07-grupo8";

// Si tu módulo relé se activa con nivel BAJO (LOW), cambia a true.
const bool RELE_ACTIVO_BAJO = false;

// ===================== 2. PINES HARDWARE REAL =====================
const int PIN_POT_NIVEL   = 34;  // Pin 5  (izq.) - ADC1 (compatible con Wi-Fi)
const int PIN_BOTON_FALLA = 32;  // Pin 7  (izq.) - INPUT_PULLUP hacia GND común
const int PIN_ACTUADOR    = 4;   // Pin 26 (der.) - Relé IN (antes de R) + R 220 Ω + LED
const int PIN_LED_FLUJO   = 2;   // LED azul integrado del ESP32 (flujo de botellas / alerta)

// ===================== 3. TÓPICOS UBIDOTS =====================
char TOPIC_PUBLISH[96];
char TOPIC_SUB_LINEA[128];
char TOPIC_SUB_VEL[128];

WiFiClient espClient;
PubSubClient mqtt(espClient);

// ===================== 4. VARIABLES DE PROCESO A07 (10/10 STEM) =====================
// Códigos de falla (codigo_falla):
// 0 = Normal | 1 = Subllenado (<85%) | 2 = Sobrellenado (>98%)
// 3 = Falta de tapas (clic corto)    | 4 = Estación bloqueada / Atasco (clic largo >=2s)
bool   lineaActiva       = false;
float  consignaVelocidad = 24.0;   // 0 - 30 env/min (Downlink cmd_velocidad)
float  velocidadActual   = 0.0;
float  nivelLlenado      = 95.0;   // Valor estable publicado (0 - 100 %)
float  nivelFiltrado     = 95.0;   // Filtro EMA interno para eliminar ruido ADC Wi-Fi
bool   potInicializado   = false;
int    envasesContados   = 0;
int    envasesRechazados = 0;
int    estadoEstacion    = 0;      // 0:Paro, 1:Llenado, 2:Tapado, 3:Etiquetado
int    codigoFalla       = 0;      // 0..4
float  eficienciaPct     = 100.0;  // % envases aprobados sobre total

// Temporizadores no bloqueantes
unsigned long lastTelemetryMs   = 0;
unsigned long lastPotMs         = 0;
unsigned long lastFallaPubMs    = 0;
unsigned long lastCycleMs       = 0;
unsigned long lastReconnectMs   = 0;
unsigned long pulsoFlujoHastaMs = 0;
unsigned long fallaTapaHastaMs  = 0;
unsigned long lastBlinkAlertaMs = 0;
bool          estadoBlinkAlerta = false;

// Estado del pulsador físico (debounce + clic corto / largo)
bool          botonPresionado   = false;
bool          atascoDisparado   = false;
unsigned long botonInicioMs     = 0;
unsigned long lastDebounceMs    = 0;

const unsigned long TELEMETRY_INTERVAL_MS = 5000;  // 5 s (cuida 4,000 dots/día STEM)
const unsigned long POT_INTERVAL_MS       = 200;   // Lectura filtrada del potenciómetro
const unsigned long LONG_PRESS_MS         = 2000;  // 2 s sostenido = Estación bloqueada
const unsigned long DEBOUNCE_MS           = 50;
const float         POT_EMA_ALPHA         = 0.18;  // Suavizado exponencial
const float         POT_DEADBAND_PCT      = 1.2;   // Banda muerta: ignora micro-variaciones < 1.2%

// ===================== 5. CONTROL FÍSICO DE SALIDAS =====================
void aplicarSalidaBanda(bool encender) {
  int nivelPin = encender ? (RELE_ACTIVO_BAJO ? LOW : HIGH)
                          : (RELE_ACTIVO_BAJO ? HIGH : LOW);
  digitalWrite(PIN_ACTUADOR, nivelPin);
}

void calcularEficiencia() {
  int total = envasesContados + envasesRechazados;
  if (total == 0) {
    eficienciaPct = 100.0;
  } else {
    eficienciaPct = (envasesContados * 100.0) / total;
  }
}

void actualizarLedFlujo() {
  unsigned long ahora = millis();
  if (codigoFalla == 4) {
    // Parpadeo rápido de emergencia en atasco
    if (ahora - lastBlinkAlertaMs >= 150) {
      lastBlinkAlertaMs = ahora;
      estadoBlinkAlerta = !estadoBlinkAlerta;
      digitalWrite(PIN_LED_FLUJO, estadoBlinkAlerta ? HIGH : LOW);
    }
  } else if (ahora < pulsoFlujoHastaMs) {
    digitalWrite(PIN_LED_FLUJO, HIGH);
  } else {
    digitalWrite(PIN_LED_FLUJO, LOW);
  }
}

// ===================== 6. PUBLICACIÓN UPLINK (8 UPLINK + 2 DOWNLINK = 10 STEM) =====================
void publicarTelemetria(const char* motivo) {
  if (!mqtt.connected()) return;
  calcularEficiencia();

  char payload[320];
  snprintf(
    payload, sizeof(payload),
    "{\"nivel_llenado\":%.1f,\"velocidad_linea\":%.1f,\"envases_contados\":%d,"
    "\"envases_rechazados\":%d,\"estado_estaciones\":%d,\"estado_linea_ack\":%d,"
    "\"codigo_falla\":%d,\"eficiencia_pct\":%.1f}",
    nivelLlenado,
    velocidadActual,
    envasesContados,
    envasesRechazados,
    estadoEstacion,
    lineaActiva ? 1 : 0,
    codigoFalla,
    eficienciaPct
  );

  bool ok = mqtt.publish(TOPIC_PUBLISH, payload);
  Serial.printf("[UPLINK %s] %s -> %s\n", motivo, ok ? "OK" : "ERROR", payload);
}

// ===================== 7. LECTURA DE POTENCIÓMETRO (FILTRO 3 ETAPAS) Y PULSADOR =====================
void leerPotenciometro() {
  // Etapa 1: 32 muestras con media recortada (descarta 6 menores y 6 mayores para eliminar picos Wi-Fi)
  int muestras[32];
  for (int i = 0; i < 32; i++) {
    muestras[i] = analogRead(PIN_POT_NIVEL);
    delayMicroseconds(120);
  }
  // Ordenamiento simple (insertion sort) sobre 32 enteros
  for (int i = 1; i < 32; i++) {
    int key = muestras[i];
    int j = i - 1;
    while (j >= 0 && muestras[j] > key) {
      muestras[j + 1] = muestras[j];
      j--;
    }
    muestras[j + 1] = key;
  }
  long sumaCentral = 0;
  for (int i = 6; i < 26; i++) {
    sumaCentral += muestras[i];
  }
  float lecturaCruda = ((sumaCentral / 20.0) / 4095.0) * 100.0;
  if (lecturaCruda < 0.0)   lecturaCruda = 0.0;
  if (lecturaCruda > 100.0) lecturaCruda = 100.0;

  // Etapa 2: Filtro paso-bajo exponencial (EMA)
  if (!potInicializado) {
    nivelFiltrado   = lecturaCruda;
    nivelLlenado    = round(lecturaCruda * 2.0) / 2.0; // Redondeo a 0.5 %
    potInicializado = true;
  } else {
    nivelFiltrado = (POT_EMA_ALPHA * lecturaCruda) + ((1.0 - POT_EMA_ALPHA) * nivelFiltrado);
  }

  // Etapa 3: Banda muerta (±1.2 %) + ajuste limpio a extremos 0 % y 100 %
  if (nivelFiltrado <= 1.0) {
    nivelLlenado = 0.0;
  } else if (nivelFiltrado >= 99.0) {
    nivelLlenado = 100.0;
  } else if (fabs(nivelFiltrado - nivelLlenado) >= POT_DEADBAND_PCT) {
    nivelLlenado = round(nivelFiltrado * 2.0) / 2.0; // Pasos limpios de 0.5 %
  }

  // Evaluación con histéresis para evitar oscilaciones en los bordes (85 % y 98 %)
  if (codigoFalla != 4 && millis() >= fallaTapaHastaMs) {
    int nuevaFalla = codigoFalla;
    if (!lineaActiva) {
      nuevaFalla = 0;
    } else {
      if (codigoFalla == 1) {
        if (nivelLlenado >= 86.0) nuevaFalla = (nivelLlenado > 98.5) ? 2 : 0;
      } else if (codigoFalla == 2) {
        if (nivelLlenado <= 97.5) nuevaFalla = (nivelLlenado < 84.5) ? 1 : 0;
      } else {
        if (nivelLlenado < 84.5)      nuevaFalla = 1; // Subllenado
        else if (nivelLlenado > 98.5) nuevaFalla = 2; // Sobrellenado / Derrame
        else                          nuevaFalla = 0;
      }
    }
    if (nuevaFalla != codigoFalla && (millis() - lastFallaPubMs >= 1500)) {
      codigoFalla    = nuevaFalla;
      lastFallaPubMs = millis();
      publicarTelemetria("CAMBIO_ESTADO_NIVEL");
    }
  }
}

void leerBotonFallas() {
  bool lecturaActiva = (digitalRead(PIN_BOTON_FALLA) == LOW); // INPUT_PULLUP: LOW = presionado
  unsigned long ahora = millis();

  if (lecturaActiva && !botonPresionado) {
    if (ahora - lastDebounceMs > DEBOUNCE_MS) {
      botonPresionado = true;
      atascoDisparado = false;
      botonInicioMs   = ahora;
      lastDebounceMs  = ahora;
    }
  }
  else if (lecturaActiva && botonPresionado) {
    // Mantener >= 2 s -> FALLA CRÍTICA: ESTACIÓN BLOQUEADA / ATASCO (Enclave local)
    if (!atascoDisparado && (ahora - botonInicioMs >= LONG_PRESS_MS)) {
      atascoDisparado = true;
      lineaActiva     = false;
      velocidadActual = 0.0;
      estadoEstacion  = 0;
      codigoFalla     = 4;
      aplicarSalidaBanda(false); // Paro físico inmediato del Relé + LED
      Serial.println("[BOTON LARGO >=2s] ATASCO / ESTACION BLOQUEADA -> Paro físico del Relé!");
      publicarTelemetria("FALLA_ATASCO_EDGE");
    }
  }
  else if (!lecturaActiva && botonPresionado) {
    unsigned long duracion = ahora - botonInicioMs;
    botonPresionado = false;
    lastDebounceMs  = ahora;

    // Clic corto (< 2 s) -> FALLA: FALTA DE TAPAS (envase rechazado)
    if (!atascoDisparado && duracion >= DEBOUNCE_MS) {
      if (lineaActiva) {
        envasesRechazados++;
        codigoFalla       = 3;
        fallaTapaHastaMs  = ahora + 6000; // Visible 6 s en SCADA
        pulsoFlujoHastaMs = ahora + 300;
        Serial.println("[BOTON CORTO] FALLA: FALTA DE TAPAS -> Envase rechazado (+1)!");
        publicarTelemetria("FALLA_FALTA_TAPAS");
      } else if (codigoFalla == 4) {
        // Si estaba bloqueada en paro, un clic corto despeja el estado de alarma local
        codigoFalla = 0;
        Serial.println("[BOTON CORTO] Alarma de atasco despejada localmente. Lista para arranque.");
        publicarTelemetria("DESPEJE_ATASCO");
      }
    }
  }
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
    aplicarSalidaBanda(lineaActiva);
    if (!lineaActiva) {
      estadoEstacion  = 0;
      velocidadActual = 0.0;
      if (codigoFalla != 4) codigoFalla = 0;
    } else {
      // Arrancar desde Ubidots despeja el bloqueo anterior y retoma estación 1
      codigoFalla     = 0;
      estadoEstacion  = 1;
      velocidadActual = consignaVelocidad;
      pulsoFlujoHastaMs = millis() + 150;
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

// ===================== 9. WI-FI Y MQTT NO BLOQUEANTES =====================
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
    Serial.println("\n[Wi-Fi] Sin conexión aún, operando en Edge y reintentando...");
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
    leerPotenciometro();
    publicarTelemetria("INICIO_CONEXION");
  } else {
    Serial.printf("FALLÓ (rc=%d). Reintentando en 4 s...\n", mqtt.state());
  }
}

// ===================== 10. MÁQUINA DE ESTADOS A07 + PULSO LED =====================
void actualizarProcesoA07() {
  if (!lineaActiva || consignaVelocidad < 1.0) {
    if (!lineaActiva) {
      estadoEstacion  = 0;
      velocidadActual = 0.0;
    } else {
      velocidadActual = 0.0;
    }
    return;
  }

  // Cada envase completo tiene 3 estaciones (Llenado -> Tapado -> Etiquetado)
  // A 24 env/min = 2.5 s por botella => ~833 ms por estación
  unsigned long intervaloEstacion = (unsigned long)(20000.0 / consignaVelocidad);
  if (intervaloEstacion < 350) intervaloEstacion = 350;

  if (millis() - lastCycleMs >= intervaloEstacion) {
    lastCycleMs = millis();
    estadoEstacion++;
    pulsoFlujoHastaMs = millis() + 120; // Destello visible del LED azul en cada paso

    if (estadoEstacion > 3) {
      estadoEstacion = 1;
      // Clasifica botella según nivel físico real del potenciómetro (85% - 98%)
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
      eficienciaPct     = 100.0;
      Serial.println("[TEST] Contadores reiniciados a 0.");
      publicarTelemetria("RESET_CONTADORES");
    } else if (c == 'S') {
      Serial.printf("[ESTADO] Linea=%s | Vel=%.1f | Est=%d | Nivel=%.1f%% | OK=%d | Rej=%d | Falla=%d\n",
                    lineaActiva ? "ON" : "OFF", velocidadActual, estadoEstacion,
                    nivelLlenado, envasesContados, envasesRechazados, codigoFalla);
    }
  }
}

// ===================== 12. SETUP Y LOOP =====================
void setup() {
  Serial.begin(115200);
  pinMode(PIN_ACTUADOR, OUTPUT);
  pinMode(PIN_LED_FLUJO, OUTPUT);
  pinMode(PIN_BOTON_FALLA, INPUT_PULLUP);
  analogReadResolution(12); // 0 - 4095
  analogSetPinAttenuation(PIN_POT_NIVEL, ADC_11db); // Rango completo 0 - 3.3 V estable
  aplicarSalidaBanda(false);
  digitalWrite(PIN_LED_FLUJO, LOW);

  snprintf(TOPIC_PUBLISH,   sizeof(TOPIC_PUBLISH),   "/v1.6/devices/%s", DEVICE_LABEL);
  snprintf(TOPIC_SUB_LINEA, sizeof(TOPIC_SUB_LINEA), "/v1.6/devices/%s/cmd_linea/lv", DEVICE_LABEL);
  snprintf(TOPIC_SUB_VEL,   sizeof(TOPIC_SUB_VEL),   "/v1.6/devices/%s/cmd_velocidad/lv", DEVICE_LABEL);

  Serial.println("\n=== Grupo 8 | Caso A07 — ESP32 Real <-> Ubidots STEM ===");
  Serial.println("Pines: Pot 10k=GPIO34 (Pin 5) | Botón=GPIO32 (Pin 7) | Relé+LED=GPIO4 (Pin 26) | Flujo=GPIO2");
  Serial.println("Botón: Clic corto = Falta de tapas | Mantener 2s = Atasco (paro físico)");
  Serial.println("Serie: [S] Estado | [R] Reset contadores");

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
  leerBotonFallas();

  if (millis() - lastPotMs >= POT_INTERVAL_MS) {
    lastPotMs = millis();
    leerPotenciometro();
  }

  actualizarProcesoA07();
  actualizarLedFlujo();

  if (millis() - lastTelemetryMs >= TELEMETRY_INTERVAL_MS) {
    lastTelemetryMs = millis();
    publicarTelemetria("PERIODICO_5S");
  }
}

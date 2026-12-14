# Guía Maestra del Proyecto Hemi 2 — Caso A07: Línea de Embotellado Automatizada

- **Grupo:** Grupo 8 (6.º A Diurna · UTMACH · 2026-2)
- **Integrantes:** Neyls Flores Merchan, Terry Cuenca Guzmán, German Ordoñez Ordoñez, Juan Paladines Carrera
- **Plataforma IoT asignada:** **Ubidots STEM** *(Dashboard Integrado · **SIN Node-RED**)*
- **Defensa en vivo (Proyecto Hemi 2 — 20%):** **Semana 16** (04–08 de enero de 2027)
- **Capítulo de Libro (Examen Final — 30%):** **Semana 17** (11–15 de enero de 2027)

---

## 1. ¿En qué consiste exactamente el Proyecto Hemi 2? (Más allá de solo enviar datos)

Sí, la base es conectar un **ESP32 real en protoboard física** con sensores y actuadores reales y enviarlo directo a **Ubidots STEM** (eliminando Node-RED). Sin embargo, la rúbrica oficial (`4 × 25%`) exige **cuatro bloques obligatorios**:

1. **Telemetría real continua (Uplink — 25%):** Leer sensores físicos conectados al ESP32 y enviar sus valores en JSON directo a Ubidots STEM mediante **MQTT** (`industrial.api.ubidots.com:1883`) o HTTP/REST.
2. **Control bidireccional con retroalimentación (Downlink — 25%):** Desde los widgets del Dashboard de Ubidots (**Switch** y **Slider**), enviar órdenes al ESP32 para accionar **actuadores físicos en la protoboard** (iniciar/detener la línea, cambiar la consigna de velocidad) y publicar de regreso la confirmación real (`estado_linea_ack`).
3. **Automatización en la nube + Seguridad (25%):** Como Ubidots STEM tiene dashboard integrado, la guía exige crear **reglas automáticas en la nube (`Ubidots Events`)** para alarmas, histéresis o enclaves, y autenticar el dispositivo con **Ubidots Token**.
4. **Dashboard HMI ergonómico + Histórico + Defensa ante fallos (25%):** Panel claro con indicadores, gráficas históricas, y demostrar en vivo que el sistema responde y se recupera ante **fallos simulados** (nivel fuera de rango, estación bloqueada, falta de envases, caída temporal de Wi-Fi).

---

## 2. Traducción del Caso A07 a Hardware Real (Configuración Confirmada al 13 dic 2026)

### 2.1. Montaje Físico Definitivo del Equipo (Circuito limpio sin DHT11)

Con los componentes finales cableados y verificados (incluyendo la derivación del relé antes de la resistencia de 220 Ω, el potenciómetro de 10 kΩ y el pulsador de 4 pines), el mapeo real para **A07 — Línea de Embotellado** es:

| Componente Físico | Pin Físico ESP32 (38 pines) | GPIO | Conexión Exacta | Rol en A07 / Tag en Ubidots |
| :--- | :---: | :---: | :--- | :--- |
| **Potenciómetro 10 kΩ** | **Pin 5** (izq.) | `GPIO 34` (ADC1) | Extremos a `Pin 1 (3V3)` y `GND común`; pata central a `GPIO 34` *(no usar 5V)* | **`nivel_llenado` (0–100%)**: `85–98%` OK, `<85%` Subllenado (`codigo_falla=1`), `>98%` Sobrellenado (`codigo_falla=2`) |
| **Pulsador 4 pines** | **Pin 7** (izq.) | `GPIO 32` (`INPUT_PULLUP`) | Una pata a `Pin 7`; pata en diagonal opuesta a `GND común` (`Pin 38`) | **Fallas físicas:** clic corto = Falta de tapas (`codigo_falla=3`); mantener ≥ 2 s = Atasco (`codigo_falla=4`, paro físico del relé) |
| **Relé 5V + LED (220 Ω)** | **Pin 26** (der.) | `GPIO 4` | `Pin 26` llega a una fila → camino 1 directo a `IN` del Relé (antes de R); camino 2 a `R 220 Ω` → ánodo LED → `GND común`. Relé `VCC` → `Pin 19 (Vin 5V)`, `GND` → `GND común` (`Pin 38`) | **Actuador principal de línea (`cmd_linea` Downlink → Relé/LED + `estado_linea_ack` Uplink)** |
| **LED azul integrado** | En placa | `GPIO 2` | Integrado en el ESP32 | **Flujo visual de botellas:** parpadea al ritmo de `cmd_velocidad` (y rápido en atasco) |
| **Lógica interna ESP32** | — | — | Máquina de estados no bloqueante + filtro ADC de 3 etapas | `velocidad_linea`, `estado_estaciones` (0–3), `envases_contados`, `envases_rechazados`, `eficiencia_pct` |

> **Verificación rápida:** Consulta la guía detallada en [`hardware_esquematicos/PINOUT_Y_CABLEADO_ESP32_38PINES.md`](hardware_esquematicos/PINOUT_Y_CABLEADO_ESP32_38PINES.md).

### 2.2. Tabla Modular de Expansión (Opcional si se añaden más sensores en enero)

| Función en A07 (Línea de Embotellado) | Tag en Ubidots | Flujo | Opción A (Kit completo recomendado) | Opción B (Alternativa con componentes básicos) |
| :--- | :--- | :---: | :--- | :--- |
| **Nivel de llenado (0–100%, obj. 95%)** | `nivel_llenado` | Uplink | Sensor ultrasónico **HC-SR04** (mide altura de líquido/envase) | **Potenciómetro** en `GPIO 34` (ADC1) simulando nivel 0–100% |
| **Detección de envase / conteo** | `envases_contados` | Uplink | Sensor óptico **IR (TCRT5000 / FC-51)** en `GPIO 32` | **Pulsador** (`INPUT_PULLUP`) cada pulsación = 1 envase |
| **Detección de falla / falta de tapas** | `envases_rechazados` | Uplink | Sensor IR/final de carrera + validación de nivel fuera de `85–98%` | **Pulsador de falla** (`GPIO 33`) o nivel fuera de rango |
| **Velocidad de línea (0–30 env/min)** | `velocidad_linea` | Uplink | Calculada por el ESP32 según consigna y ciclo activo | Calculada por el ESP32 según `cmd_velocidad` y estado real |
| **Máquina de estados (3 estaciones)** | `estado_estaciones` | Uplink | `0`: Paro · `1`: Llenado · `2`: Tapado · `3`: Etiquetado | Igual (`0–3`), reflejado con **3 LEDs de estación** en protoboard |
| **Actuador principal (Banda / Motor)** | `cmd_linea` (in) / `estado_linea_ack` (out) | Downlink + ACK | **Módulo Relé** (`GPIO 26`) activando motor DC / bomba / indicador | **LED verde** o **LED integrado (`GPIO 2`)** + relé |
| **Actuador de dosificación / desvío** | `cmd_velocidad` (in) | Downlink | **Servomotor SG90** (`GPIO 25`) o PWM en motor según consigna | **LED PWM / Buzzer** (`GPIO 27`) variando frecuencia/brillo |
| **Alarma local física** | `alarma_activa` | Uplink | **LED rojo (`GPIO 17`) + Buzzer (`GPIO 16`)** | **LED rojo** en protoboard |

---

## 3. Arquitectura de Comunicaciones (Sin Node-RED)

- **Protocolo principal:** MQTT v3.1.1 sobre Wi-Fi 2.4 GHz (librería `PubSubClient` en Arduino IDE).
- **Broker oficial:** `industrial.api.ubidots.com` · **Puerto:** `1883`
- **Autenticación:** `MQTT_USER = <TU_UBIDOTS_TOKEN>` · `MQTT_PASS = ""` (vacío)
- **Dispositivo (Device Label):** `a07-embotellado`
- **Tópico Uplink (Publicar JSON empaquetado cada 5 s):**
  ```text
  /v1.6/devices/a07-embotellado
  ```
  Ejemplo de payload:
  ```json
  {"nivel_llenado":95,"velocidad_linea":24,"envases_contados":14,"envases_rechazados":1,"estado_estaciones":2,"estado_linea_ack":1}
  ```
- **Tópicos Downlink (Suscripción exacta con `/lv` para recibir valor limpio):**
  ```text
  /v1.6/devices/a07-embotellado/cmd_linea/lv
  /v1.6/devices/a07-embotellado/cmd_velocidad/lv
  ```
- **Cuidado con cuota STEM (4,000 dots/día):** Con 6–8 variables cada 5 segundos se consumen ~72–96 dots/minuto (~960 dots en una demostración de 10 minutos). **Nunca** usar intervalos menores a 3 segundos en continuo ni `delay()` bloqueantes en `loop()`.

---

## 4. Configuración Paso a Paso en Ubidots STEM

### 4.1. Cuenta y Dispositivo
1. Crear cuenta gratuita en [https://stem.ubidots.com](https://stem.ubidots.com).
2. Ir al icono de perfil (arriba a la derecha) → **API Credentials** → copiar el **Default Token** (`BBFF-...`).
3. Al encender el ESP32 con el firmware PoC (`poc_ubidots_sem15.ino`), Ubidots creará automáticamente el dispositivo **`a07-embotellado`** y sus variables en **Devices → Devices**.
4. Crear manualmente (si aún no aparecen) las dos variables de control tipo *Raw* dentro de `a07-embotellado`:
   - `cmd_linea` (valor inicial `0`)
   - `cmd_velocidad` (valor inicial `24`)

### 4.2. Diseño del Dashboard HMI Ergonómico (**Data → Dashboards**)
Crear un dashboard llamado **`A07 — Línea de Embotellado (Grupo 8)`** organizado en 3 filas:
- **Fila 1 — Control Operativo (Downlink):**
  - Widget **Switch** → ligado a `cmd_linea` (*"Inicio / Paro de Línea"*).
  - Widget **Slider** (mín `0`, máx `30`, paso `2`) → ligado a `cmd_velocidad` (*"Consigna de Velocidad (env/min)"*).
  - Widget **Indicator** (verde/gris) → ligado a `estado_linea_ack` (*"Confirmación Física (ACK)"*).
- **Fila 2 — Supervisión en Tiempo Real (Uplink):**
  - Widget **Gauge** (`0–100 %`, zona verde `85–98%`) → `nivel_llenado`.
  - Widget **Gauge** (`0–30 env/min`) → `velocidad_linea`.
  - Widget **Metric / Indicator** → `estado_estaciones` (`0: Paro, 1: Llenado, 2: Tapado, 3: Etiquetado`).
- **Fila 3 — Producción e Histórico:**
  - Dos widgets **Metric** → `envases_contados` y `envases_rechazados`.
  - Widget **Line Chart** (ventana últimos 15–60 min) → `nivel_llenado` y `velocidad_linea`.

### 4.3. Reglas de Automatización en la Nube (**Data → Events**)
Configurar las **3 alarmas obligatorias de A07**:
1. **Alarma — Nivel Incorrecto:** `IF nivel_llenado < 85 OR nivel_llenado > 98` (mientras `estado_linea_ack == 1`) → Acción: activar variable/alerta o enviar correo de aviso.
2. **Alarma — Estación Bloqueada:** `IF velocidad_linea == 0 AND estado_linea_ack == 1` durante `> 10 s` → Acción: alerta crítica / forzar `cmd_linea = 0` (enclave de seguridad).
3. **Alarma — Falta de Envases:** `IF envases_contados` sin cambios (inactividad en ventana activa) → Acción: notificación de reabastecimiento.

---

## 5. Plan de 5 Pruebas de Aceptación (Semana 16)

| # | Escenario de Prueba | Acción a ejecutar en vivo | Resultado esperado verificable |
| :---: | :--- | :--- | :--- |
| 1 | **Producción normal** | Activar `cmd_linea = 1` y `cmd_velocidad = 24`. | LED/Relé físico activo, `estado_linea_ack = 1`, secuencia de estaciones `1→2→3`, `nivel_llenado ≈ 95%`, conteo ascendente. |
| 2 | **Cambio de consigna** | Mover Slider `cmd_velocidad` de `24` a `12` (o `30`). | El ESP32 ajusta el ritmo del ciclo y el gauge `velocidad_linea` converge a la nueva consigna. |
| 3 | **Defecto de llenado** | Variar sensor físico (o simular) para bajar nivel a `< 85%`. | Sube `envases_rechazados`, se enciende LED rojo/buzzer y se dispara el Evento de nivel incorrecto en Ubidots. |
| 4 | **Falta de tapas / bloqueo** | Activar condición de falla o bloquear sensor de estación. | Se activa alarma de estación bloqueada / falta de tapas y la línea ejecuta paro seguro. |
| 5 | **Recuperación y reconexión** | Desconectar/reconectar Wi-Fi del ESP32 o restablecer `cmd_linea`. | El ESP32 reconecta automáticamente al broker MQTT sin reiniciar Ubidots y retoma telemetría e histórico. |

---

## 6. Evidencias a Capturar para el Examen Final (Capítulo de Libro · Semana 17)

Todas las capturas deben guardarse en el repositorio GitHub dentro de `/img/` con resolución mínima **1920 × 1080 px**:
- `A07_fig01_arquitectura_4capas.png` — Diagrama limpio de arquitectura 4 capas (ya tenemos versión base; se exportará en alta resolución).
- `A07_fig02_dashboard_hmi_tiempo_real.png` — Captura completa del Dashboard HMI de Ubidots operando en vivo con gráficas históricas.
- `A07_fig03_control_bidireccional_y_hardware.png` — Evidencia combinada: pulsación de Switch/Slider en Ubidots + foto/Monitor Serie del ESP32 ejecutando la salida y devolviendo ACK.
- `A07_fig04_reglas_ubidots_events.png` — Captura de las reglas configuradas en **Ubidots Events** y disparo de alarma.

---

## 7. Siguiente Paso Inmediato (Actualizado 13 dic 2026)
1. **Hoy domingo 13 dic:** Conectar el **potenciómetro de 10 kΩ** en `GPIO 34` (`Pin 5`, alimentado a `3V3`) y adaptar el firmware para leer el potenciómetro (`nivel_llenado`), el DHT11 (`GPIO 27`) y accionar el Relé + LED (`GPIO 4`).
2. **Mañana lunes 14 dic (en clase con el ingeniero):** Acoplar y validar el ESP32 real ↔ Ubidots STEM en vivo. Si el avance queda validado por el docente, el equipo puede quedar liberado de asistir el **miércoles 16 dic**.
3. **Miércoles 16 dic (límite Semana 15):** Defensa del acoplamiento A07 ↔ Ubidots STEM (si no quedó cerrado el lunes).
4. **Enero 2027 (Sem 16 y Sem 17):** Presentación final del Proyecto Hemi 2 en vivo (04–08 ene) y entrega del Capítulo de Libro (11–15 ene).

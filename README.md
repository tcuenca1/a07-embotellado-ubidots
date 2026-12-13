# A07 — Línea de Embotellado Automatizada (ESP32 + Ubidots STEM)

[![Licencia: MIT](https://img.shields.io/badge/Licencia-MIT-blue.svg?style=flat)](./LICENSE)
[![Hardware: ESP32](https://img.shields.io/badge/Hardware-ESP32%20(38%20pines)-E7352C.svg?style=flat)](./hardware_esquematicos/PINOUT_Y_CABLEADO_ESP32_38PINES.md)
[![Protocolo: MQTT v3.1.1](https://img.shields.io/badge/Protocolo-MQTT%20v3.1.1-660066.svg?style=flat)](./firmware_esp32/a07_embotellado_ubidots/a07_embotellado_ubidots.ino)
[![Plataforma: Ubidots STEM](https://img.shields.io/badge/Plataforma-Ubidots%20STEM-00A8E8.svg?style=flat)](https://stem.ubidots.com)

Sistema IoT de supervisión y control bidireccional para una **línea de embotellado automatizada (Caso A07 — Grupo 8)** implementado directamente sobre un **ESP32 real** conectado por **MQTT** a **Ubidots STEM** (sin intermediarios como Node-RED). Proyecto del Segundo Hemisemestre de la asignatura **Internet de las Cosas** (6.º A Diurna · UTMACH · 2026-2).

---

## Características principales

- **Telemetría real continua (Uplink):** Lectura física del nivel de llenado (`0–100 %`) mediante potenciómetro de 10 kΩ en ADC1 (`GPIO 34`), simulación física de fallas por pulsador (`GPIO 32`: clic corto = falta de tapas, mantener 2 s = estación bloqueada con paro físico), máquina de estados de 3 estaciones (`Llenado → Tapado → Etiquetado`) y cálculo de eficiencia de calidad (`eficiencia_pct`).
- **Control bidireccional con confirmación física (Downlink + ACK):** Arranque/paro remoto desde Ubidots (`cmd_linea`) accionando módulo relé y LED indicador en `GPIO 4`, ajuste de consigna de velocidad (`cmd_velocidad`, `0–30 env/min`) reflejado en el parpadeo del LED azul integrado (`GPIO 2`) y confirmación inmediata (`estado_linea_ack`).
- **Optimización de cuota STEM:** Empaquetado de telemetría en un único payload JSON cada 5 segundos y publicación inmediata por evento de control para respetar el límite gratuito de `4,000 dots/día`.
- **Automatización en la nube:** Reglas configuradas en **Ubidots Events** para alarmas de nivel fuera de rango (`< 85 %` o `> 98 %`), estación bloqueada y falta de envases.
- **Reconexión no bloqueante:** Recuperación automática de Wi-Fi y broker MQTT sin `delay()` bloqueantes en `loop()`.

---

## Arquitectura

| Capa | Componentes | Responsabilidad |
| :--- | :--- | :--- |
| **1. Sensores y Actuadores** | Potenciómetro 10 kΩ (`GPIO 34`), Pulsador 4 pines (`GPIO 32`), Relé 5 V + LED 220 Ω (`GPIO 4`), LED flujo (`GPIO 2`) | Adquisición de nivel, disparo físico de fallas, accionamiento de banda y pulso visual de flujo |
| **2. Nodo Edge (ESP32)** | ESP32 DevKit 38 pines · Arduino C++ (`WiFi.h`, `PubSubClient`) | Lectura ADC1, enclave local de atasco, máquina de estados A07, cliente MQTT no bloqueante |
| **3. Transporte** | Wi-Fi 2.4 GHz · MQTT v3.1.1 (`industrial.api.ubidots.com:1883`) | Uplink a `/v1.6/devices/a07-embotellado` y Downlink por `.../lv` |
| **4. Plataforma IoT** | Ubidots STEM (Devices, Dashboard HMI + HTML Canvas SCADA, Tank, Events) | Animación SCADA en vivo de la banda, histórico, controles Switch/Slider y alarmas |

### Mapeo de pines (ESP32 de 38 pines, USB hacia abajo)

| Componente | Pin físico ESP32 | GPIO | Conexión |
| :--- | :---: | :---: | :--- |
| **Potenciómetro 10 kΩ** | **Pin 5** (izq.) | `GPIO 34` (ADC1) | Extremos a `Pin 1 (3V3)` y `GND común`; cursor central a `Pin 5` |
| **Pulsador 4 pines** | **Pin 7** (izq.) | `GPIO 32` (`INPUT_PULLUP`) | Una pata a `Pin 7`; pata en diagonal opuesta a `GND común` (`Pin 38`) |
| **Relé 5 V + LED (220 Ω)** | **Pin 26** (der.) | `GPIO 4` | `Pin 26` a fila común → rama 1 directa a `IN` del relé; rama 2 a `R 220 Ω` → ánodo LED → `GND común`. Relé `VCC` → `Pin 19 (Vin 5V)`, `GND` → `GND común` (`Pin 38`) |
| **LED azul integrado** | En placa | `GPIO 2` | Parpadeo al ritmo de `cmd_velocidad` (flujo de botellas) y alerta rápida en atasco |

---

## Puesta en marcha

### Requisitos

- Placa **ESP32 DevKit (38 pines)** con cable USB de datos.
- **Arduino IDE 2.x** con soporte para placas **ESP32** (`ESP32 Dev Module`).
- Librería instalada desde el Gestor de Librerías de Arduino IDE:
  - `PubSubClient` (Nick O'Leary)
- Cuenta gratuita en [Ubidots STEM](https://stem.ubidots.com).

### Instalación y ejecución

1. Clona este repositorio:
   ```bash
   git clone https://github.com/tcuenca1/a07-embotellado-ubidots.git
   cd a07-embotellado-ubidots
   ```
2. Abre `firmware_esp32/a07_embotellado_ubidots/a07_embotellado_ubidots.ino` en **Arduino IDE**.
3. Configura tus credenciales en la sección 1 del sketch:
   - `WIFI_SSID` y `WIFI_PASS` (red Wi-Fi 2.4 GHz).
   - `UBIDOTS_TOKEN` (Default Token `BBFF-...` de tu cuenta Ubidots STEM).
   - Ajusta `RELE_ACTIVO_BAJO` (`true` o `false`) según el tipo de módulo relé.
4. Compila y carga el firmware en el ESP32 (`115200` baudios en el Monitor Serie).
5. En Ubidots STEM verifica la creación automática del dispositivo `a07-embotellado`, crea las variables de control `cmd_linea` y `cmd_velocidad`, y arma el Dashboard HMI y los Events siguiendo `GUIA_MAESTRA_PROYECTO_A07_UBIDOTS.md`.

---

## Estructura del proyecto

```text
a07-embotellado-ubidots/
├── firmware_esp32/
│   ├── a07_embotellado_ubidots/     # Firmware principal con hardware real (Pot 10k + DHT11 + Relé/LED)
│   └── poc_ubidots_sem15/           # Prueba de concepto inicial MQTT <-> Ubidots STEM
├── hardware_esquematicos/           # Pinout ESP32 38 pines, cableado y fotos de protoboard
├── img/                             # Evidencias gráficas en alta resolución (>= 1920x1080 px)
├── plataforma_iot/                  # Notas de configuración de variables, HMI y Ubidots Events
├── GUIA_MAESTRA_PROYECTO_A07_UBIDOTS.md
├── LICENSE
└── README.md
```

---

## Licencia y autoría

Distribuido bajo licencia **MIT**. Consulta el archivo [LICENSE](./LICENSE) para más detalles.

Desarrollado por **Terry Cuenca** ([@tcuenca1](https://github.com/tcuenca1)), **Neyls Flores Merchan**, **German Ordoñez Ordoñez** y **Juan Paladines Carrera** (Grupo 8 · UTMACH).

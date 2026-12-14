# Guía Definitiva de Pines y Cableado — Proyecto A07 (ESP32 38 Pines)

Referencias visuales en esta carpeta: `00_pinout_esp32_38pines_esp32io.png`, `06_pinout_esp32_varias_vistas.jpg` y `08_protoboard_foto_esp32_montado.jpg`.

> **Orientación de la placa:** Coloca el ESP32 (38 pines) con el **puerto USB apuntando hacia abajo**.
> - **Lado izquierdo:** Pines **1 (arriba)** hasta **19 (abajo)**.
> - **Lado derecho:** Pines **38 (arriba)** hasta **20 (abajo)**.

---

## 1. Mapa definitivo de conexiones (Circuito limpio A07 — Sin DHT11)

| Componente | Pin físico ESP32 | GPIO | Conexión exacta | Función en A07 (Línea de Embotellado) |
| :--- | :---: | :---: | :--- | :--- |
| **Alimentación lógica 3.3 V** | **Pin 1** (izq., arriba) | `3V3` | Hacia un extremo del **Potenciómetro 10 kΩ** | Referencia de 3.3 V para el ADC1 *(nunca usar 5 V aquí)* |
| **Alimentación Relé 5 V** | **Pin 19** (izq., abajo) | `Vin 5V` | Cable macho-hembra hacia **`VCC` del Relé** | Alimenta la bobina del módulo relé de 5 V |
| **Tierra común (GND)** | **Pin 38** (der., arriba) | `GND` | Hacia el **riel/fila GND común** de la protoboard | Referencia común para Relé `GND`, cátodo del LED, extremo 2 del Potenciómetro y una pata del Pulsador |
| **Potenciómetro 10 kΩ** | **Pin 5** (izq., 5.º desde arriba) | `GPIO 34` (`ADC1`) | • Extremo 1 → `Pin 1 (3V3)`<br>• Pata central (cursor) → **`Pin 5 (GPIO 34)`**<br>• Extremo 2 → **`GND común`** (`Pin 38`) | **Sensor físico de `nivel_llenado` (0–100 %):** `85–98 %` OK · `< 85 %` Subllenado · `> 98 %` Sobrellenado |
| **Pulsador de 4 pines** | **Pin 7** (izq., 7.º desde arriba) | `GPIO 32` (`INPUT_PULLUP`) | Colocado cruzando el canal central:<br>• 1 pata de un lado → **`Pin 7 (GPIO 32)`**<br>• 1 pata en **diagonal opuesta** → **`GND común`** (`Pin 38`) | **Simulador físico de fallas (sin resistencia externa):**<br>• **Clic corto (< 2 s):** Falta de tapas (`codigo_falla = 3`, +1 rechazo)<br>• **Mantener ≥ 2 s:** Estación bloqueada / Atasco (`codigo_falla = 4`, paro físico inmediato del Relé) |
| **Módulo Relé 5 V + LED + R 220 Ω** | **Pin 26** (der.) | `GPIO 4` | El cable del **`Pin 26`** llega a una fila de la protoboard y desde esa **misma fila** salen 2 caminos separados:<br>1. Directo al pin **`IN` del Relé** *(antes de la resistencia)*<br>2. Hacia **R 220 Ω** → **pata larga (+) del LED** → **pata corta (−)** a **`GND común`**<br>*(Relé `VCC` → `Pin 19`, Relé `GND` → `GND común`)* | **Actuador principal de banda/motor (`cmd_linea` Downlink + `estado_linea_ack` Uplink):** enciende fijo en marcha y se corta localmente en atasco |
| **LED azul integrado** | En placa | `GPIO 2` | Integrado en el ESP32 *(no requiere cables)* | **Flujo visual de botellas:** parpadea al ritmo real de `cmd_velocidad` (y parpadeo rápido de alerta en atasco) |

---

## 2. Reglas de verificación antes de conectar el USB

1. **Relé `IN` siempre ANTES de la resistencia de 220 Ω:** el cable del `Pin 26 (GPIO 4)` y el cable `IN` del relé comparten directamente la misma fila de la protoboard. Nunca conectar `IN` del lado del LED (el LED cae a ~2 V y el relé no activaría).
2. **Potenciómetro siempre a 3.3 V (`Pin 1`), NUNCA a `Vin 5V` (`Pin 19`):** los pines ADC del ESP32 solo admiten 0–3.3 V. Si al girar en sentido horario baja en vez de subir el `%`, intercambia los dos cables de las patas extremas (`3V3` ↔ `GND`).
3. **Pulsador en diagonal:** en botones de 4 patas, conectar dos patas en diagonal opuesta garantiza que el botón esté normalmente abierto (si pareciera siempre presionado, gíralo 90°).
4. **Bornes de potencia del relé (`NO`, `COM`, `NC`):** dejarlos desconectados en la práctica académica (**no conectar 110 V / 220 V**). Si el relé activa en nivel BAJO, cambiar `RELE_ACTIVO_BAJO = true` en `a07_embotellado_ubidots.ino`.
5. **Solo pines seguros y ADC1:** `GPIO 34` pertenece a **ADC1** (funciona con Wi-Fi activo; ADC2 no sirve con Wi-Fi), y ninguno de los pines usados (`4`, `32`, `34`, `2`) interfiere con el arranque ni con la memoria flash.

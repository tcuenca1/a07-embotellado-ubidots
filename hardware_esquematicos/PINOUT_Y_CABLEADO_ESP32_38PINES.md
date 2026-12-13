# 02 — Hardware, pines y cableado

Referencias visuales: `capturas/00_pinout_esp32_38pines_esp32io.png`, `06_pinout_esp32_varias_vistas.jpg` y `08_protoboard_foto_esp32_montado.jpg`. Los diagramas de cableado dibujados durante la sesión se mostraron en el chat y no quedaron como archivos; las tablas de abajo contienen la misma información.

## Pines del ESP32 (resumen)
| Tipo | Pines |
|---|---|
| Solo entrada, sin pull-up | GPIO 34, 35, 36, 39 |
| No usar (flash) | GPIO 6 a 11 |
| Cuidado en el arranque | GPIO 0, 2, 12, 15 (y 5 con matices) |
| Seguros | 4, 13, 14, 16 a 19, 21 a 23, 25 a 27, 32, 33 |
| Del USB (no tocar) | GPIO 1 (TX0) y 3 (RX0) |
| I2C | SDA = 21, SCL = 22 |
| SPI | MOSI = 23, MISO = 19, SCK = 18, CS = 5 |
| UART2 | TX = 17, RX = 16 |
| LED integrado | GPIO 2 |
| ADC con WiFi | usar solo ADC1 (GPIO 32 a 39); ADC2 no funciona con WiFi activo |

## Numeración física (la del diagrama oficial)
- Con la placa y el **USB hacia abajo**: lado izquierdo pines **1 (arriba) a 19 (abajo)**, lado derecho **38 (arriba) a 20 (abajo)**.
- Pin 1 = 3V3, pin 14 = GND, pin 19 = Vin (5 V), pin 32 y 38 = GND.

## Asignación de pines del proyecto
| Función | GPIO | Pin n.º | Lado |
|---|---|---|---|
| DHT DATA | 27 | 11 | izquierdo |
| LED 1 (verde) | 4 | 26 | derecho |
| LED 2 (rojo/estado) | 17 | 28 | derecho |
| Botón (con INPUT_PULLUP) | 32 | 7 | izquierdo |
| Relé IN | 26 | 10 | izquierdo |
| 3V3 | — | 1 | izquierdo |
| GND | — | 14 y 32 | izq. y der. |
| 5 V para el relé | — | 19 (Vin) | izquierdo |

Ninguno es pin de flash, de arranque ni del USB.

## Lo que va en la protoboard y lo que no
| Pieza | ¿En la protoboard? |
|---|---|
| ESP32 | Sí, a horcajadas en el canal central, sin USB mientras se cablea |
| Módulo DHT | Sí, sus 3 pines en 3 filas seguidas |
| LED y resistencias de 220 Ω | Sí, las patas hacen de cable |
| Botón de 4 patas | Sí, cruzando el canal central |
| **Relé** | **No**: se conecta con los macho-hembra |
| Resistencias de 10 kΩ | De reserva (el botón usa la pull-up interna del ESP32) |

## Cómo funciona la protoboard
- Cada **fila numerada** une sus 5 huecos de un lado: izquierda (j, i, h, g, f) o derecha (a, b, c, d, e).
- El canal central separa ambos lados: no hay conexión entre ellos.
- Cada pin del ESP32 ocupa un hueco de su fila; los demás huecos de esa fila son "ese mismo pin".

## Posición del ESP32 en tu protoboard (según la foto)
- Ocupa las **filas 14 a 32**.
- Pines izquierdos en la columna **i** (hueco libre: **j**); pines derechos en la columna **d** (hueco libre: **e**).
- Pin izquierdo `n` está en la fila `33 − n`; pin derecho `n` está en la fila `n − 6`. **Las filas son aproximadas (±1): cuenta siempre desde el pin.**

## Jumpers macho-macho (7)
| N.º | De (hueco libre del pin) | A |
|---|---|---|
| 1 | Pin 1, 3V3: **j32** | **i42** (VCC del DHT) |
| 2 | Pin 11, GPIO27: **j22** | **i41** (DATA del DHT) |
| 3 | Pin 14, GND: **j19** | **i40** (GND del DHT) |
| 4 | Pin 7, GPIO32: **j26** | **i44** (botón) |
| 5 | Pin 32, GND: **e26** | **e46** (GND común de LED y botón) |
| 6 | Pin 28, GPIO17: **e22** | **e48** (LED 2) |
| 7 | Pin 26, GPIO4: **e20** | **e50** (LED 1) |

En la foto ya había un jumper rojo del pin 1 hacia el riel derecho; se debe sacar del riel y llevarlo a i42.

## Componentes en la protoboard
- **DHT**: pines en **j42, j41, j40**, con el cuerpo colgando a la izquierda. Orden dibujado: VCC arriba, DATA en medio, GND abajo. **Leer las letras impresas del módulo** y ajustar si es otro.
- **Botón**: patas izquierdas en **f44 y f46**, derechas en **a44 y a46**.
- **LED 1**: pata corta en b46, pata larga en b47. Resistencia de 220 Ω de **d47 a d50**.
- **LED 2**: pata corta en d46, pata larga en d45. Resistencia de 220 Ω de **c45 a c48**.
- La fila 46 es el GND común (cátodos, pata del botón y jumper 5).
- Si el botón parece siempre pulsado, girarlo 90°.

## Relé (fuera de la protoboard)
- `VCC` del relé con macho-hembra a **j14** (pin 19, Vin 5 V).
- `IN` del relé con el otro macho-hembra a **j23** (pin 10, GPIO26).
- `GND` del relé: **falta un tercer cable hembra**; dejarlo sin conectar hasta tenerlo.
- Los bornes **NO, COM, NC** no se conectan a nada en las prácticas (solo se oye el "clic"). **No conectar 110 o 220 V.**
- Muchos módulos con optoacoplador se activan con nivel BAJO; probar y, si es así, invertir `RELE_ON` y `RELE_OFF` en el código.

## Orden recomendado de armado
1. Fase 1 (lo que piden las guías): DHT + LED 1 (jumpers 1, 2, 3, 5 y 7).
2. Fase 2: botón (jumper 4) y LED 2 (jumper 6).
3. Fase 3: relé, cuando haya un tercer cable.
4. Conectar el USB al final.

## Antes de empezar
Comprobar que junto a cada pin quede un hueco libre en su fila. En la foto se ve que sí (un hueco libre por lado).

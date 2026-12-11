# Scanning Thermal Monitor with Overheat Alarm (STM32F103, bare-metal)

**EEE 212 – Microprocessors, Bilkent University (Fall 2026) · Self-proposed, TA-approved project**

A device that watches an area (a stove, an electrical panel, a 3D printer…) for overheating. A narrow 5° field-of-view infrared thermometer (**MLX90614-DCI**) sits on a two-servo pan-tilt bracket and scans a **12 × 9 grid** in a zig-zag pattern. The result is drawn as a colour heat map on a 1.8" TFT. If a point exceeds 50 °C in a single scan the device shows **WARNING**; if the same region (±1 cell) exceeds it in two consecutive scans it raises an **ALARM**: the buzzer sounds and the hot cell is highlighted. A push button silences the alarm.

Every microcontroller peripheral (GPIO, clock, timers, PWM, I2C, SPI, USART, EXTI) is configured **at register level, without HAL**.

---

## Data flow

![Block diagram](docs/block_diagram.png)

| Link | Peripheral | Settings |
|---|---|---|
| MLX90614 → MCU | I2C1 (PB6/PB7) | 100 kHz, PEC (CRC-8) checked, bus-lockup recovery |
| MCU → servos | TIM2 CH1/CH2 (PA0/PA1) | 50 Hz, 1 µs resolution, 5° = 56 µs |
| MCU → TFT | SPI1 (PA5/PA7) + PA2/PA3/PA4 | 9 MHz, mode 0, RGB565 |
| MCU → buzzer | TIM3 CH3 (PB0) | 2 kHz, 50 % duty |
| Buttons → MCU | EXTI13/14 (PB13/PB14) | Internal pull-up, 20 ms confirmed debounce |
| MCU → PC | USART1 (PA9/PA10) | 115200 8N1 |
| ST-Link ↔ MCU | SWD | Programming |

## Wiring

![Wiring diagram](docs/wiring_diagram.png)

> The servos and the buzzer are powered from a **separate 5 V supply** (USB-C breakout + charger), not from the Blue Pill or the PC's USB port. **All grounds are common.**

| Blue Pill | Connection |
|---|---|
| PA0 / PA1 | Pan servo (bottom) / tilt servo (top), orange wire |
| PA2 / PA3 / PA4 | TFT RST / DC (A0) / CS |
| PA5 / PA7 | TFT SCL (SCK) / SDA (MOSI) |
| PA9 / PA10 | CP2102 RXD / TXD |
| PB0 | 1 kΩ → BC547 base (buzzer driver) |
| PB6 / PB7 | MLX90614 SCL / SDA |
| PB8 / PB9 / PB15 | Test pins TP1 (scan) / TP2 (draw) / TP3 (alarm) |
| PB12 | KY-008 laser S |
| PB13 / PB14 | Button 1 (silence) / Button 2 (screen) – other leg to GND |
| 3V3 | MLX90614 VIN, TFT VCC and BL |
| SWD | ST-Link V2 (3V3, DIO, CLK, GND) |

## Hardware

| Part | Qty |
|---|---|
| STM32F103C8T6 Blue Pill | 1 |
| ST-Link V2 | 1 |
| GY-906 MLX90614ESF-**DCI** (5° FOV) | 1 |
| SG90 servo (180°) + pan-tilt bracket | 2 + 1 |
| 1.8" ST7735S TFT 128×160 (SPI) | 1 |
| Passive buzzer + BC547 + 1 kΩ | 1 |
| Push button (tact switch) | 2 |
| KY-008 laser module (bonus) | 1 |
| CP2102 USB-TTL | 1 |
| USB-C breakout + 5 V charger | 1 |
| 470 µF / 16 V capacitor (servo supply) | 1 |

## Requirements (approved proposal, `docs/proposal.pdf`)

| SYS | Requirement (summary) | Status |
|---|---|---|
| 001 | "SENSOR ERROR" on the TFT if the sensor does not respond within 1 s; I2C at 100 kHz | ✅ 505 ms (scope check pending) |
| 002 | Both servos at 50 Hz (±2 %), pulse 1.0–2.0 ms | ✅ 1062–1678 µs (scope check pending) |
| 003 | 12 × 9 grid, 5° steps, zig-zag; 56 µs (±10 %) per step | ✅ (scope check pending) |
| 004 | Scan ≤ 30 s, a new scan every 35 s (±5 %) | ✅ 16.7 s → ~25 s (230 ms dwell), interval 35 000 ms |
| 005 | Scan progress (ROW x/9), each row drawn within 0.5 s | ✅ 3 ms |
| 006 | Within 1 s of scan end: ≥ 48 × 36 bilinear map, blue → yellow, colour scale | ✅ 63 ms (96 × 72) |
| 007 | MAX / MIN / AVG / ambient with one decimal; hottest cell marked | ✅ |
| 008 | When not in alarm, > 50.0 °C shows "WARNING", buzzer silent | ✅ |
| 009 | Exceeded in two consecutive scans within ±1 cell → ALARM within 1 s; scanning continues | ✅ |
| 010 | In alarm: 2 kHz buzzer, "ALARM", cell highlight; button silences within 100 ms | ✅ (scope check pending) |

Detailed test results and remaining tests: [TESTS.md](TESTS.md)

## Software

```
firmware/
├── Src/main.c        clock, SysTick, UART, servos, laser, I2C + MLX90614, buzzer,
│                     buttons, scan state machine, map, alarm logic
├── Src/tft.c         SPI1 + ST7735 driver (on our own SPI code)
├── Inc/tft.h, font5x7.h
├── Inc/stm32f1xx.h … CMSIS register definitions (ST / ARM)
├── startup/          ST startup file (GCC)
├── STM32F103C8Tx_FLASH.ld
└── Makefile
```

**Key constants (`main.c`)**

| Constant | Value | Meaning |
|---|---|---|
| `PAN_CENTER` / `TILT_CENTER` | 1370 / 1720 µs | Measured centre positions |
| `STEP_US` | 56 µs | 5° step (1000 µs = 90° measured) |
| `DWELL_MS` | 230 ms | Servo + sensor settling time per point |
| `SCAN_PERIOD_MS` | 35 000 ms | Period between scans (SYS-004) |
| `THRESH_CENTI` | 5000 | 50.00 °C threshold |

**How it works**
- The scan is a non-blocking state machine driven by the 1 ms SysTick: "move to cell → wait → measure → next cell", no `delay` calls.
- The pan servo is mounted reversed, so column 1 = left (1678 µs) and column 12 = right (1062 µs). On the tilt axis 1496 µs = top row.
- States: `MONITORING → WARNING → ALARM`. The alarm latches until Button 1 is pressed, like a real fire alarm.
- Buttons are caught by EXTI and confirmed in SysTick by staying LOW for 20 ms, which stops buzzer noise from creating false presses.
- After every scan the UART prints a table plus one machine-readable line for a PC:
  `DATA,<scan_no>,<state 0/1/2>,<ambient ×100>,<108 cells ×100>`

**Screens**
- **Main screen:** heat map, statistics, colour scale, status bar.
- **RAW DATA (Button 2):** hottest 5 cells with raw values, threshold, state, live reading, scan time and interval, hot-cell counts.

**Bonus features**
- Raw data screen (✅ tested)
- Laser pointing: in alarm, between scans the servos turn to the hot cell and the laser blinks at 4 Hz (⏳ to be tested)

## Building and flashing

**Prebuilt:** `hex/thermal_monitor_tested.hex` (latest version tested on the board) or `hex/thermal_monitor_latest.hex` (adds the laser-pointing bonus, not yet tested). STM32 ST-LINK Utility → *Target → Connect* → *File → Open* → *Program & Verify*.

**Keil µVision 5**
1. New project, device STM32F103C8. Run-Time Environment: *CMSIS → CORE* and *Device → Startup*.
2. Add `firmware/Src/main.c` and `firmware/Src/tft.c`.
3. *Options → C/C++*: define `STM32F103xB`, include path `firmware/Inc`.
4. *Options → Target*: ✅ Use MicroLIB. *Debug*: ST-Link, SW, Reset and Run.

**GCC**
```sh
cd firmware
make                 # build/thermal_monitor.hex
make flash           # flash with st-flash
make BUZZER_TEST=1   # buzzer-only test build
```

Serial monitor: CP2102 port, **115200** baud.

## Third-party files

- CMSIS core headers – ARM, Apache-2.0 (`firmware/licenses/ARM_CMSIS_LICENSE.txt`)
- STM32F1 device headers and startup file – STMicroelectronics (`firmware/licenses/ST_CMSIS_Device_F1_License.md`)
- 5×7 font – Adafruit GFX Library, BSD (`firmware/licenses/Adafruit_GFX_font_license.txt`)

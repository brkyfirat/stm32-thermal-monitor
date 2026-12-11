# Tests

Every requirement is demonstrated and tested one by one in the demo. This file records the measurements made so far and the tests still to do.

## ✅ Tested on the board

| Test | Result |
|---|---|
| 72 MHz clock, 1 ms SysTick | UART counter advances exactly 1000 ms per second |
| Servo calibration | 1000 → 2000 µs = 90° (both servos) → **5° = 56 µs** |
| Servo centres | pan 1370 µs, tilt 1720 µs; range pan 1062–1678, tilt 1496–1944 µs |
| Scan direction | Row 1 = top, first row left to right, zig-zag correct |
| I2C + MLX90614 | Room ~22 °C, hand ~31 °C, error counter 0 (PEC checks pass) |
| SYS-001 SENSOR ERROR | **505 ms** after unplugging SDA (limit 1 s) |
| TFT | Border, R/G/B/Y colours, palette and text correct |
| SYS-004 | Scan 16 677 ms (150 ms dwell), interval **35 000 ms** |
| SYS-005 | Row draw at most **3 ms** (limit 500 ms) |
| SYS-006 | Map draw **63 ms** (limit 1 s) |
| Sensor accuracy | Heater read ~283 °C; after removing it all cells returned to 21–22 °C |
| SYS-008 | WARNING shown, buzzer silent |
| SYS-009 / 010 | ALARM, buzzer sounds, Button 1 silences and returns to MONITORING |
| Button 2 | Main screen ↔ RAW DATA switching works |
| Noise | Buzzer interference was triggering the buttons → fixed with 20 ms confirmation and by returning the buzzer GND directly to the USB-C supply |

## ⏳ Remaining tests

**In the lab (oscilloscope)**
- [ ] SYS-001: SCL (PB6) frequency **100 kHz**. With SDA unplugged, from the 3.3 V rise to the fall of TP2 (PB9) **≤ 1 s**.
- [ ] SYS-002: PA0 and PA1 at **50 Hz ±2 %**, pulse **1.0–2.0 ms**.
- [ ] SYS-003: Pulse difference between two consecutive steps **50–62 µs**.
- [ ] SYS-004: TP1 (PB8, roll mode) HIGH time **≤ 30 s**, rising edges **35 s ±1.75 s** apart.
- [ ] SYS-005: TP2 pulses during the scan **≤ 0.5 s**.
- [ ] SYS-006: From the fall of TP1 to the fall of TP2 **≤ 1 s**.
- [ ] SYS-009: From the fall of TP1 to the rise of TP3 (PB15) **≤ 1 s**.
- [ ] SYS-010: **2 kHz ±5 %** on PB0. Watching the button pin and PB0 together, press to silence **≤ 100 ms**.

**On the board**
- [ ] Is the scan time **~25 s** (≤ 30 s) with 230 ms dwell?
- [ ] **Cup test:** does a ceramic cup of boiling water read above 50 °C from 30 / 50 / 80 cm? The demo distance will be chosen from this.
- [ ] SYS-009 ±1-cell rule: moving the heat source by 2+ cells (≥ 10°) between two scans must **not** trigger the alarm.
- [ ] Laser and sensor mounted in parallel and aligned: the laser dot must match where the LIVE reading peaks.
- [ ] Bonus: laser pointing. In alarm the laser must blink over the hot cell and turn off when silenced.
- [ ] (Recommended) 1N4148 diode across the buzzer, 100 nF on the buttons.

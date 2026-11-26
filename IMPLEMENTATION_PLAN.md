# HeadLink — Step-by-Step Implementation Plan & Circuit Design

**Project Title:** HeadLink: An Assistive Communication Interface Controlled by Head Movements  
**Target Level:** 3rd-Year Biomedical Engineering — Microcontrollers Course  
**Platform:** Arduino UNO R3 + Wokwi Simulator + Physical Breadboard Prototype

---

## Stage-by-Stage Roadmap

| Stage | Goal | Key Deliverables | Validation Gate |
| :--- | :--- | :--- | :--- |
| **Stage 1** | Architecture, Circuit Design & Plan | `IMPLEMENTATION_PLAN.md`, pinout & I2C address map, FSM specification | Verify all Wokwi part types, pin names, and I2C addresses against official docs (no conflicts). |
| **Stage 2** | Firmware & Wokwi Configuration | `sketch/sketch.ino`, `diagram.json`, `libraries.txt`, `wokwi.toml` | Verify JSON validity, official Wokwi pin names, non-blocking `millis()` FSM, and zero `delay()` in `loop()`. |
| **Stage 3** | Compilation & Error Resolution | Compiled AVR firmware (`arduino:avr:uno`) via `arduino-cli` | Zero compilation errors and acceptable RAM/Flash usage on ATmega328P (32 KB Flash, 2 KB SRAM). |
| **Stage 4** | Wokwi Simulation & Functional Testing | Live Wokwi simulation tests + Serial Monitor logs | Pass neutral, right tilt, left tilt, forward tilt (confirm + buzzer), return-to-neutral lock, and calibration button tests. |
| **Stage 5** | Engineering Documentation | `README.md` with wiring table, Mermaid flowchart, beginner-friendly explanations, and honest test matrix | Confirm every requirement is documented and clearly distinguish verified simulation tests vs. manual hardware tests. |

---

## Hardware & Circuit Design

### Component Selection (Official Wokwi & Physical Equivalents)

| Function | Physical Part | Official Wokwi Type | Wokwi ID | Key Attributes / Notes |
| :--- | :--- | :--- | :--- | :--- |
| Microcontroller | Arduino UNO R3 (ATmega328P) | `wokwi-arduino-uno` | `uno` | 5V logic, Hardware I2C on `A4` (SDA) & `A5` (SCL) |
| Head Tilt Sensor | MPU6050 (GY-521 breakout) | `wokwi-mpu6050` | `mpu` | I2C address `0x68` (default, `AD0` unconnected/LOW). Physical GY-521 has onboard 3.3V regulator for 5V `VCC`. |
| Display | 16x2 Character LCD with PCF8574T I2C Backpack | `wokwi-lcd1602` | `lcd` | `"pins": "i2c"`, `"i2cAddress": "0x27"` |
| Auditory Feedback | Passive Piezo Buzzer | `wokwi-buzzer` | `bz1` | `"mode": "smooth"`; driven by `tone()` / `noTone()` |
| Calibration Input | Tactile Pushbutton Switch | `wokwi-pushbutton` | `btn1` | `"color": "blue"`, `"label": "CALIBRATE"`, `"key": "c"`; wired active-LOW with `INPUT_PULLUP` |

### Pin Assignment & Shared I2C Bus Design

Both the **MPU6050** (`0x68`) and the **16x2 I2C LCD** (`0x27`) communicate over the Arduino UNO's shared hardware I2C bus (`Wire` library). Because their 7-bit I2C addresses are distinct (`0x68` vs. `0x27`), they share `A4` (SDA) and `A5` (SCL) cleanly without bus contention.

| Arduino UNO Pin | Wokwi Pin Name | Connected Component & Pin | Signal / Role |
| :--- | :--- | :--- | :--- |
| `5V` | `uno:5V` | `mpu:VCC`, `lcd:VCC` | +5V power rail |
| `GND` | `uno:GND.1`, `uno:GND.2`, `uno:GND.3` | `mpu:GND`, `lcd:GND`, `bz1:1`, `btn1:2.l` | Common ground reference |
| `A4 (SDA)` | `uno:A4` | `mpu:SDA`, `lcd:SDA` | Shared I2C Data line |
| `A5 (SCL)` | `uno:A5` | `mpu:SCL`, `lcd:SCL` | Shared I2C Clock line |
| `D8` | `uno:8` | `bz1:2` | Piezo buzzer positive (`tone()`) |
| `D2` | `uno:2` | `btn1:1.l` | Calibration button (`INPUT_PULLUP`, active LOW) |

---

## Biomedical Signal Processing & Ergonomics

1. **Sensor Orientation:** Mounted flat on a headband/cap with the chip facing upward:
   - Neutral upright head: `ax ≈ 0 g`, `ay ≈ 0 g`, `az ≈ +1 g` (`+9.81 m/s²`)
   - **Right Tilt (Next Message):** Positive X acceleration (`relRoll >= +20°`)
   - **Left Tilt (Previous Message):** Negative X acceleration (`relRoll <= -20°`)
   - **Forward Tilt / Nod (Confirm Message):** Positive Y acceleration (`relPitch >= +20°`)
2. **Angle Computation (Gravity-Referenced, Zero Drift):**
   - `rawRoll  = atan2(ax, sqrt(ay * ay + az * az)) * 180.0 / PI`
   - `rawPitch = atan2(ay, sqrt(ax * ax + az * az)) * 180.0 / PI`
3. **Filtering & Calibration:**
   - MPU6050 internal Digital Low-Pass Filter set to `21 Hz`.
   - Software Exponential Moving Average (`alpha = 0.30`) sampled every `25 ms` (`40 Hz`).
   - Calibration averages 10 neutral samples (`300 ms`) to store `rollOffset` and `pitchOffset`, accommodating individual patient posture.
4. **Anti-Repeat & Anti-Flicker Design:**
   - **Hold Time (`250 ms`):** Tilt must be sustained to reject brief tremors or involuntary twitches.
   - **Hysteresis (`20°` trigger / `10°` neutral return):** Prevents chattering near the decision boundary.
   - **Return-to-Neutral Gate (`STATE_WAIT_NEUTRAL`):** Every command locks out further commands until the head returns inside `±10°` on both axes for `150 ms`.
   - **Cached 16-Character LCD Updates:** Only writes to I2C LCD when the formatted line text actually changes, eliminating `lcd.clear()` flicker.

---

## Finite State Machine (FSM) Summary

- **`STATE_CALIBRATING`**: Collects 10 baseline samples via `millis()`, computes neutral offsets, plays a brief calibration chirp, and enters `STATE_READY`.
- **`STATE_READY`**: Monitors relative roll/pitch. Holding Right/Left tilt for `250 ms` steps the message index (`NEED WATER` ↔ `NEED HELP` ↔ `IN PAIN` ↔ `CALL NURSE`) and enters `STATE_WAIT_NEUTRAL`. Holding Forward tilt for `250 ms` triggers confirmation buzzer and enters `STATE_CONFIRMED`.
- **`STATE_CONFIRMED`**: Displays `"** CONFIRMED! **"` with the selected message for `2500 ms` while buzzer sounds (`400 ms` non-blocking), then transitions to `STATE_WAIT_NEUTRAL`.
- **`STATE_WAIT_NEUTRAL`**: Prompts `"Return Neutral"` while showing the current message; unlocks back to `STATE_READY` only after both `|relRoll| < 10°` and `|relPitch| < 10°` for `150 ms`.
- **Global Calibration Interrupt (Polled with Debounce):** Pressing the calibration pushbutton from any state (other than `STATE_CALIBRATING`) immediately enters `STATE_CALIBRATING`.

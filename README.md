# HeadLink: An Assistive Communication Interface Controlled by Head Movements


**Target Users:** Patients with speech difficulties.

---

## 1. Project Overview

**HeadLink** uses a head-mounted **MPU6050** motion sensor connected to an **Arduino UNO R3** to let a user choose and confirm four essential care messages on a **16x2 I2C LCD**, with audible feedback from a **piezo buzzer**.

### Four Communication Messages
1. `NEED WATER`
2. `NEED HELP`
3. `IN PAIN`
4. `CALL NURSE`

### Head Movement Controls
| Head Movement | Condition (Relative to Calibrated Neutral) | System Action |
| :--- | :--- | :--- |
| **Right Tilt** | `tiltLR > +3.5 m/s²` (~21°, held `200 ms`) | Select **next** message (`1 → 2 → 3 → 4 → 1`) |
| **Left Tilt** | `tiltLR < -3.5 m/s²` (~21°, held `200 ms`) | Select **previous** message (`1 → 4 → 3 → 2 → 1`) |
| **Forward Tilt (Nod)** | `tiltFB > +3.5 m/s²` (~21°, held `200 ms`) | **Confirm** selected message + beep buzzer (`1000 Hz`, `400 ms`) + log `Selection Time` |
| **Backward Tilt** | `tiltFB < -3.5 m/s²` (~21°, held `200 ms`) | Display **`** RESPONSE! **` / `NO`** for 2 s + low beep (`600 Hz`, `250 ms`) |
| **Return to Neutral** | `|tiltLR| < 1.5` **and** `|tiltFB| < 1.5 m/s²` (~9°) | Unlock system for the next movement (prevents accidental repeats) |
| **Auto-Calibration** | Automatic on power-up or Arduino **Reset** button | Averages 10 samples (`zeroX, zeroY, zeroZ`), auto-detects gravity axis (flat or vertical mount), displays `** CALIBRATED **` |

---

## 2. Project File Structure

```text
headLink_project/
├── sketch/
│   └── sketch.ino            # Arduino UNO R3 firmware (Wire.h, 4-state FSM, auto gravity-axis calibration)
├── images/
│   ├── breadboard_prototype.jpg  # Live breadboard prototype test showing LCD output
│   ├── enclosure_exterior.jpg    # 3D-printed enclosure exterior with angled LCD, power switch, USB & DC jack
│   └── enclosure_assembly.jpg    # 3D-printed enclosure internal assembly with Arduino UNO, battery pack & I2C LCD
├── build/
│   ├── sketch.ino.hex        # Compiled AVR firmware
│   └── sketch.ino.elf        # Compiled ELF binary (used by wokwi.toml)
├── diagram.json              # Official Wokwi circuit diagram
├── libraries.txt             # Wokwi library list
├── wokwi.toml                # Wokwi CLI / VS Code configuration
├── wokwi-scenario.yaml       # Automated Wokwi CLI test scenario
├── IMPLEMENTATION_PLAN.md    # Step-by-step project roadmap
└── README.md                 # Wiring table, flowchart, beginner guide & prototype photos
```
---

## 3. Finite State Machine & Program Flowchart

```mermaid
flowchart TD
    A["Power On / setup()"] --> B["Init Serial (115200), Pins, LCD (0x27), MPU6050 (0x68)"]
    B --> C{"MPU6050 Found?"}
    C -- "No" --> D["Show 'MPU6050 ERROR!' and Stop"]
    C -- "Yes" --> E["calibrateNeutral()\nSave zeroX & zeroY\nShort beep + Show LCD"]
    E --> F["State: READY\nLCD: 'HeadLink [i/4]' & '> MESSAGE'"]

    F --> G{"Calibration Button\nPressed? (D2 LOW)"}
    G -- "Yes" --> E
    G -- "No" --> H["Read MPU6050 every 100 ms\ntiltX = ax - zeroX, tiltY = ay - zeroY"]

    H --> I{"Which tilt > 3.5 m/s²?"}
    I -- "None" --> F
    I -- "Right (tiltX > +3.5)" --> J["msgIndex = (msgIndex + 1) % 4"]
    I -- "Left (tiltX < -3.5)" --> K["msgIndex = (msgIndex + 3) % 4"]
    I -- "Forward (tiltY > +3.5)" --> L["Start Buzzer (1000 Hz, 400 ms)\nState: CONFIRMED (2 sec)"]

    J --> M["State: WAIT_NEUTRAL\nLCD: 'Return Neutral' & '> MESSAGE'"]
    K --> M
    L --> N{"2 seconds passed?"}
    N -- "No" --> L
    N -- "Yes" --> M

    M --> O{"|tiltX| < 1.5 AND\n|tiltY| < 1.5?"}
    O -- "No" --> M
    O -- "Yes" --> F
```

---

## 4. Beginner-Friendly Engineering Explanation

### How the Hardware Works
- **Arduino UNO R3:** Reads the sensor, runs the 3-state Finite State Machine, updates the LCD, and controls the buzzer.
- **MPU6050:** Measures Earth's gravity (`9.8 m/s²`). When your head is upright, gravity pulls straight down on `Z`, so `X` and `Y` are near `0`. Tilting your head right/left shifts gravity onto the `X` axis; nodding forward shifts gravity onto the `Y` axis.
- **16x2 I2C LCD:** Uses a PCF8574T I2C backpack so it only needs `SDA` and `SCL` instead of 6–10 wires.
- **Calibration Pushbutton (`INPUT_PULLUP`):** Uses the Arduino's built-in internal pull-up resistor, keeping wiring simple with zero extra resistors.

### How the Code Works (5 Key Ideas)
1. **Simple Calibration (`calibrateNeutral()`):** Reads `a.acceleration.x` and `a.acceleration.y` at rest and stores them in `zeroX` and `zeroY`. Subtracting those offsets (`tiltX = ax - zeroX`) lets each patient define their own comfortable neutral posture.
2. **3-State Finite State Machine (`READY`, `WAIT_NEUTRAL`, `CONFIRMED`):**
   - In `READY`, a right/left/forward tilt triggers one action.
   - Right after any action, the system enters `WAIT_NEUTRAL` (or `CONFIRMED` → `WAIT_NEUTRAL`), ignoring tilts until the head returns inside `±1.5 m/s²`. This completely **prevents accidental repeated commands** when holding a tilt!
3. **Hysteresis (`3.5 m/s²` trigger vs. `1.5 m/s²` neutral return):** Leaving a gap between the trigger threshold and the neutral threshold stops rapid toggling near the boundary.
4. **No LCD Flickering (`showScreen()`):** We only call `showScreen()` when the state or message actually changes—never repeatedly inside `loop()`.
5. **Non-Blocking `millis()` Timing:** Zero `delay()` calls inside `loop()`, so the calibration button, buzzer shutoff, sensor polling (`100 ms`), confirmation screen (`2000 ms`), and Serial Monitor printing (`500 ms`) all run smoothly at the same time.

---

## 5. How to Test in Wokwi (Free Browser Simulator)

1. Open [https://wokwi.com/projects/new/arduino-uno](https://wokwi.com/projects/new/arduino-uno).
2. Paste `sketch/sketch.ino` into `sketch.ino`, paste `diagram.json` into `diagram.json`, and add the 4 libraries from `libraries.txt`.
3. Click the green **Play** button and click the blue **MPU6050** board to open its sliders:
   - **Switch forward through all 4 messages:** Move **Acceleration X** to `+0.5` → LCD shows `> NEED HELP` → move **X** back to `0` → repeat `+0.5` then `0` for `IN PAIN`, then `CALL NURSE`, then back to `NEED WATER`.
   - **Switch backward:** Move **Acceleration X** to `-0.5` → back to `0`.
   - **Confirm message:** Move **Acceleration Y** to `+0.5` → LCD shows `** CONFIRMED! **` + buzzer beeps → move **Y** back to `0`.
   - **Calibrate:** Move **Acceleration X** to `+0.25` and click the blue **CALIBRATE** button → short chirp, `tiltX` resets to `0.00` in Serial Monitor.

---

## 6. Verification & Test Status

| Check / Test | Category | Status | Details |
| :--- | :--- | :--- | :--- |
| `diagram.json` syntax & official Wokwi pin verification | Static / Config | **VERIFIED (Passed)** | Valid JSON (`5 parts`, `12 connections`); all types and pin names verified against `docs.wokwi.com`. |
| Local AVR Compilation (`arduino:avr:uno`, `--warnings all`) | Build / Compiler | **VERIFIED (Passed)** | Compiled with `arduino-cli 1.4.1` and `arduino:avr 1.8.7`: **0 errors, 0 sketch warnings**. Flash: `11,390 / 32,256 bytes (35%)`, SRAM: `1,041 / 2,048 bytes (50%)`. Uses direct `Wire.h` I2C register access (compatible with both `WHO_AM_I = 0x68` MPU6050 and `0x70` MPU6500) + `Wire.setWireTimeout(25000, true)`. |
| Wokwi Live Test — Neutral Position | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed stable `State=READY` at neutral (`tiltX ≈ 0.00 to -1.47`, `tiltY ≈ ±0.49`) with zero false triggers. |
| Wokwi Live Test — Right Tilt & Anti-Repeat Hold Lock | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed `RIGHT TILT -> NEED WATER` (wrap-around from `CALL NURSE`) and `RIGHT TILT -> NEED HELP`, staying locked in `WAIT_NEUTRAL` while held (`tiltX = 9.81–10.30 m/s²`) with zero repeated commands. |
| Wokwi Live Test — Left Tilt & Anti-Repeat Hold Lock | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed `LEFT TILT -> CALL NURSE` (wrap-around from `NEED WATER`), staying locked in `WAIT_NEUTRAL` while held (`tiltX = -11.28 m/s²`). |
| Wokwi Live Test — Return to Neutral Re-Arming | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed `Returned to NEUTRAL -> READY` every time tilt returned inside `±1.5 m/s²`. |
| Wokwi Live Test — Forward Tilt Confirmation & Buzzer | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed `FORWARD TILT -> CONFIRMED` for `NEED WATER`, `CALL NURSE`, and `NEED HELP`, entering `CONFIRMED` for 2 s with buzzer activation, then unlocking on neutral return. |
| Wokwi Live Test — Calibration Pushbutton (`D2`) | Wokwi Simulation | **VERIFIED (Passed)** | Serial log confirmed `CALIBRATED -> zeroX=-1.47 zeroY=-0.98`, immediately resetting readings to `tiltX=0.00 \| tiltY=0.00` in `State=READY`. |
| Physical Breadboard & 3D-Printed Prototype | Physical Hardware | **VERIFIED (Assembled & Tested)** | Breadboard prototype and custom 3D-printed battery-powered enclosure assembled and tested live (see figures below). |

---

## 7. Physical Prototype Figures

### Figure 1 — Breadboard Prototype & Live LCD Test
*Arduino UNO R3, breadboard wiring, piezo buzzer, GY-521 MPU sensor, and 16x2 I2C LCD displaying `Return Neutral` / `> CALL NURSE` during live tilt testing.*

![HeadLink Breadboard Prototype](images/breadboard_prototype.jpg)

### Figure 2 — 3D-Printed Enclosure Exterior
*Finished 3D-printed enclosure featuring an angled 16x2 I2C LCD display, power rocker switch, USB-B programming port, and DC barrel jack.*

![HeadLink 3D-Printed Enclosure Exterior](images/enclosure_exterior.jpg)

### Figure 3 — 3D-Printed Enclosure Internal Assembly
*Compact custom 3D-printed enclosure housing the Arduino UNO R3, onboard battery pack with power switch, and integrated 16x2 I2C LCD module.*

![HeadLink 3D-Printed Enclosure Assembly](images/enclosure_assembly.jpg)

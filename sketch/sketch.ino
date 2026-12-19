#include <Wire.h>
#include <LiquidCrystal_I2C.h>

// Pins & I2C Addresses
const int     BUZZER_PIN = 8;      // Piezo buzzer positive pin
const uint8_t MPU_ADDR   = 0x68;   // GY-521 I2C address
const uint8_t LCD_ADDR   = 0x27;   // 16x2 I2C LCD address

// Four assistive communication messages
const char* messages[4] = {
  "NEED WATER",
  "NEED HELP",
  "IN PAIN",
  "CALL NURSE"
};
int msgIndex = 0;

// Adjustable thresholds & dwell time for BME 319 validation experiments
const float         TILT_THRESHOLD    = 3.5;  // m/s^2 (~21 deg); try 2.5, 3.5, 4.5
const float         NEUTRAL_THRESHOLD = 1.5;  // m/s^2 (~9 deg)
const unsigned long HOLD_TIME_MS      = 200;  // Dwell time (ms); try 100, 200, 400

// Finite State Machine (4 states)
enum State {
  READY,         // Neutral and waiting for a head movement
  WAIT_NEUTRAL,  // Command done; waiting for head to return to center
  CONFIRMED,     // Showing confirmed message and sounding buzzer
  SHOW_NO        // Showing "NO" after backward head tilt
};
State state = READY;

// LCD object
LiquidCrystal_I2C lcd(LCD_ADDR, 16, 2);

// Sensor & calibration variables (m/s^2)
float zeroX = 0.0, zeroY = 0.0, zeroZ = 0.0;
float tiltLR = 0.0, tiltFB = 0.0;  // Left/Right and Forward/Backward
int   gravityAxis = 2;             // 0=X, 1=Y, 2=Z (auto-detected on calibration)

// millis() timers (non-blocking)
unsigned long lastSensorTime      = 0;
unsigned long lastPrintTime       = 0;
unsigned long stateStartTime      = 0;
unsigned long tiltHoldStart       = 0;
unsigned long selectionStartTime  = 0;
unsigned long buzzerOffTime       = 0;
int           lastTiltDir         = 0;
bool          buzzerOn            = false;
bool          resetSelectionTimer = false;

// --- Helper: Wake up MPU6050/MPU6500 and configure +/-4g range ---
bool initMPU() {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x6B);  // PWR_MGMT_1 register
  Wire.write(0x00);  // Wake up sensor from sleep mode
  if (Wire.endTransmission() != 0) return false;

  delay(50);

  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x1C);  // ACCEL_CONFIG register
  Wire.write(0x08);  // +/-4g full-scale range (8192 LSB/g)
  if (Wire.endTransmission() != 0) return false;

  return true;
}

// --- Helper: Read X, Y, Z acceleration in m/s^2 directly over I2C ---
bool readAccel(float &ax, float &ay, float &az) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x3B);  // Start at ACCEL_XOUT_H
  if (Wire.endTransmission(false) != 0) return false;

  if (Wire.requestFrom(MPU_ADDR, (uint8_t)6) != 6) return false;

  int16_t rawX = (Wire.read() << 8) | Wire.read();
  int16_t rawY = (Wire.read() << 8) | Wire.read();
  int16_t rawZ = (Wire.read() << 8) | Wire.read();

  ax = (rawX / 8192.0f) * 9.81f;
  ay = (rawY / 8192.0f) * 9.81f;
  az = (rawZ / 8192.0f) * 9.81f;
  return true;
}

// --- Helper: Update LCD only when something changes (prevents flickering) ---
void showScreen() {
  lcd.clear();
  if (state == READY) {
    lcd.setCursor(0, 0);
    lcd.print("HeadLink [");
    lcd.print(msgIndex + 1);
    lcd.print("/4]");
    lcd.setCursor(0, 1);
    lcd.print("> ");
    lcd.print(messages[msgIndex]);
  } else if (state == WAIT_NEUTRAL) {
    lcd.setCursor(0, 0);
    lcd.print("Return Neutral");
    lcd.setCursor(0, 1);
    lcd.print("> ");
    lcd.print(messages[msgIndex]);
  } else if (state == CONFIRMED) {
    lcd.setCursor(0, 0);
    lcd.print("** CONFIRMED! **");
    lcd.setCursor(0, 1);
    lcd.print(messages[msgIndex]);
  } else if (state == SHOW_NO) {
    lcd.setCursor(0, 0);
    lcd.print("** RESPONSE! **");
    lcd.setCursor(0, 1);
    lcd.print("NO");
  }
}

// --- Helper: Start non-blocking buzzer beep ---
void beep(int freq, unsigned long durationMs) {
  tone(BUZZER_PIN, freq);
  buzzerOn = true;
  buzzerOffTime = millis() + durationMs;
}

// --- Helper: Save current head position as neutral & auto-detect gravity axis ---
void calibrateNeutral() {
  float sumX = 0.0, sumY = 0.0, sumZ = 0.0;
  int validSamples = 0;

  // Take 10 quick samples for a stable neutral reference
  for (int i = 0; i < 10; i++) {
    float ax = 0.0, ay = 0.0, az = 0.0;
    if (readAccel(ax, ay, az)) {
      sumX += ax;
      sumY += ay;
      sumZ += az;
      validSamples++;
    }
    delay(20);
  }

  if (validSamples > 0) {
    zeroX = sumX / validSamples;
    zeroY = sumY / validSamples;
    zeroZ = sumZ / validSamples;
  }

  // Auto-detect which axis is pointing up/down (gravity ~9.81 m/s^2)
  if (abs(zeroX) >= abs(zeroY) && abs(zeroX) >= abs(zeroZ)) {
    gravityAxis = 0;  // Vertical mount (X is gravity -> use Y & Z)
  } else if (abs(zeroY) >= abs(zeroX) && abs(zeroY) >= abs(zeroZ)) {
    gravityAxis = 1;  // Sideways vertical mount (Y is gravity -> use X & Z)
  } else {
    gravityAxis = 2;  // Flat mount (Z is gravity -> use X & Y)
  }

  state = READY;
  tiltHoldStart = 0;
  lastTiltDir = 0;
  selectionStartTime = millis();

  Serial.print("CALIBRATED -> zeroX="); Serial.print(zeroX, 2);
  Serial.print(" zeroY="); Serial.print(zeroY, 2);
  Serial.print(" zeroZ="); Serial.print(zeroZ, 2);
  Serial.print(" | GravityAxis=");
  Serial.println(gravityAxis == 0 ? "X (Vertical)" : (gravityAxis == 1 ? "Y (Vertical)" : "Z (Flat)"));

  lcd.clear();
  lcd.setCursor(0, 0);
  lcd.print("** CALIBRATED **");
  lcd.setCursor(0, 1);
  lcd.print("Neutral Saved!");
  delay(1000);

  showScreen();
}

// --- Helper: State name for Serial Monitor ---
const char* stateName() {
  if (state == READY)        return "READY";
  if (state == WAIT_NEUTRAL) return "WAIT_NEUTRAL";
  if (state == SHOW_NO)      return "NO";
  return "CONFIRMED";
}

void setup() {
  Serial.begin(115200);
  pinMode(BUZZER_PIN, OUTPUT);
  digitalWrite(BUZZER_PIN, LOW);

  Wire.begin();
  Wire.setWireTimeout(25000, true);  // Auto-recover if a loose wire or spike glitches I2C
  lcd.init();
  lcd.backlight();
  lcd.print("HeadLink Starting");

  if (!initMPU()) {
    Serial.println("ERROR: MPU not found at 0x68! Check SDA(A4)/SCL(A5).");
    lcd.clear();
    lcd.print("MPU6050 ERROR!");
    while (true) {}
  }

  Serial.println("HeadLink Ready!");
  calibrateNeutral();  // Calibrates automatically on power-up or Arduino Reset button
}

void loop() {
  unsigned long now = millis();

  // 1. Turn off buzzer automatically when its time is up
  if (buzzerOn && (long)(now - buzzerOffTime) >= 0) {
    noTone(BUZZER_PIN);
    digitalWrite(BUZZER_PIN, LOW);
    buzzerOn = false;
  }

  // 2. Read MPU and run Finite State Machine every 100 ms
  if (now - lastSensorTime >= 100) {
    lastSensorTime = now;

    float ax = 0.0, ay = 0.0, az = 0.0;
    if (!readAccel(ax, ay, az)) return;

    // Select the two non-gravity axes automatically
    if (gravityAxis == 0) {
      tiltLR = ay - zeroY;  // Left / Right
      tiltFB = az - zeroZ;  // Forward / Backward
    } else if (gravityAxis == 1) {
      tiltLR = ax - zeroX;
      tiltFB = az - zeroZ;
    } else {
      tiltLR = ax - zeroX;
      tiltFB = ay - zeroY;
    }

    if (state == READY) {
      // Detect dominant tilt direction: 1=Right, -1=Left, 2=Forward, -2=Backward, 0=None
      int dir = 0;
      if (abs(tiltLR) >= abs(tiltFB)) {
        if (tiltLR > TILT_THRESHOLD)       dir = 1;
        else if (tiltLR < -TILT_THRESHOLD) dir = -1;
      } else {
        if (tiltFB > TILT_THRESHOLD)       dir = 2;
        else if (tiltFB < -TILT_THRESHOLD) dir = -2;
      }

      if (dir == 0) {
        tiltHoldStart = 0;  // Not tilted -> reset dwell timer
        lastTiltDir   = 0;
      } else {
        if (dir != lastTiltDir) {
          lastTiltDir   = dir;
          tiltHoldStart = now;  // Direction changed -> restart dwell timer
        }

        // Trigger only after holding the same tilt for HOLD_TIME_MS
        if (now - tiltHoldStart >= HOLD_TIME_MS) {
          tiltHoldStart = 0;
          lastTiltDir   = 0;

          if (dir == 1) {
            msgIndex = (msgIndex + 1) % 4;          // Right tilt -> Next (1->2->3->4)
            Serial.print("RIGHT TILT -> ");
            Serial.println(messages[msgIndex]);
            state = WAIT_NEUTRAL;
            showScreen();
          } else if (dir == -1) {
            msgIndex = (msgIndex + 3) % 4;          // Left tilt -> Previous (4->3->2->1)
            Serial.print("LEFT TILT -> ");
            Serial.println(messages[msgIndex]);
            state = WAIT_NEUTRAL;
            showScreen();
          } else if (dir == 2) {                    // Forward tilt -> Confirm
            float elapsedSec = (now - selectionStartTime) / 1000.0;
            Serial.print("FORWARD TILT -> CONFIRMED: ");
            Serial.print(messages[msgIndex]);
            Serial.print(" | Selection Time: ");
            Serial.print(elapsedSec, 2);
            Serial.println(" s");
            state = CONFIRMED;
            stateStartTime = now;
            resetSelectionTimer = true;
            beep(1000, 400);
            showScreen();
          } else if (dir == -2) {                   // Backward tilt -> NO
            Serial.println("BACKWARD TILT -> NO");
            state = SHOW_NO;
            stateStartTime = now;
            beep(600, 250);
            showScreen();
          }
        }
      }
    }
    else if (state == CONFIRMED || state == SHOW_NO) {
      // Show confirmed or "NO" screen for 2 seconds, then wait for neutral
      if (now - stateStartTime >= 2000) {
        state = WAIT_NEUTRAL;
        showScreen();
      }
    }
    else if (state == WAIT_NEUTRAL) {
      // Unlock next command only after head returns to center
      if (abs(tiltLR) < NEUTRAL_THRESHOLD && abs(tiltFB) < NEUTRAL_THRESHOLD) {
        Serial.println("Returned to NEUTRAL -> READY");
        state = READY;
        if (resetSelectionTimer) {
          selectionStartTime = now;  // Start timer for next message task
          resetSelectionTimer = false;
        }
        showScreen();
      }
    }
  }

  // 3. Print live debug info to Serial Monitor every 500 ms
  if (now - lastPrintTime >= 500) {
    lastPrintTime = now;
    Serial.print("State="); Serial.print(stateName());
    Serial.print(" | Msg="); Serial.print(messages[msgIndex]);
    Serial.print(" | tiltLR="); Serial.print(tiltLR, 2);
    Serial.print(" | tiltFB="); Serial.println(tiltFB, 2);
  }
}

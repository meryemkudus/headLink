/*
 * HeadLink: Head-Controlled Assistive Communication Interface
 * Hardware: Arduino UNO R3, MPU6050, 16x2 I2C LCD, Piezo Buzzer, Pushbutton
 *
 * Controls:
 *   - Right Tilt   (tiltX > +3.5 m/s^2) -> Next message
 *   - Left Tilt    (tiltX < -3.5 m/s^2) -> Previous message
 *   - Forward Tilt (tiltY > +3.5 m/s^2) -> Confirm message + Buzzer
 *   - Neutral      (|tiltX| < 1.5 and |tiltY| < 1.5) -> Enables next command
 *   - Button (D2)  -> Calibrates current head posture as neutral (0, 0)
 */

#include <Wire.h>
#include <Adafruit_MPU6050.h>
#include <Adafruit_Sensor.h>
#include <LiquidCrystal_I2C.h>

// Pins
const int BUTTON_PIN = 2;   // Calibration pushbutton (connected to GND)
const int BUZZER_PIN = 8;   // Piezo buzzer positive pin

// Four assistive communication messages
const char* messages[4] = {
  "NEED WATER",
  "NEED HELP",
  "IN PAIN",
  "CALL NURSE"
};
int msgIndex = 0;

// Adjustable thresholds & dwell time for BME 319 validation experiments
const float TILT_THRESHOLD      = 3.5;   // m/s^2 (~21 deg); try 2.5, 3.5, 4.5
const float NEUTRAL_THRESHOLD   = 1.5;   // m/s^2 (~9 deg)
const unsigned long HOLD_TIME_MS = 200;  // Dwell time (ms); try 100, 200, 400

// Finite State Machine (3 states)
enum State {
  READY,         // Neutral and waiting for a head movement
  WAIT_NEUTRAL,  // Command done; waiting for head to return to center
  CONFIRMED      // Showing confirmed message and sounding buzzer
};
State state = READY;

// Hardware objects
Adafruit_MPU6050 mpu;
LiquidCrystal_I2C lcd(0x27, 16, 2);

// Sensor & calibration variables
float zeroX = 0.0, zeroY = 0.0;
float tiltX = 0.0, tiltY = 0.0;

// millis() timers (non-blocking)
unsigned long lastSensorTime     = 0;
unsigned long lastPrintTime      = 0;
unsigned long stateStartTime     = 0;
unsigned long tiltHoldStart      = 0;
unsigned long selectionStartTime = 0;
unsigned long buzzerOffTime      = 0;
unsigned long lastButtonTime     = 0;
int lastTiltDir                  = 0;
bool buzzerOn                    = false;
bool resetSelectionTimer         = false;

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
  }
}

// --- Helper: Start non-blocking buzzer beep ---
void beep(int freq, unsigned long durationMs) {
  tone(BUZZER_PIN, freq);
  buzzerOn = true;
  buzzerOffTime = millis() + durationMs;
}

// --- Helper: Save current head position as the new neutral (0, 0) ---
void calibrateNeutral() {
  sensors_event_t a, g, temp;
  mpu.getEvent(&a, &g, &temp);
  zeroX = a.acceleration.x;
  zeroY = a.acceleration.y;
  state = READY;
  tiltHoldStart = 0;
  selectionStartTime = millis();

  Serial.print("CALIBRATED -> zeroX=");
  Serial.print(zeroX, 2);
  Serial.print(" zeroY=");
  Serial.println(zeroY, 2);

  beep(1400, 150);
  showScreen();
}

// --- Helper: State name for Serial Monitor ---
const char* stateName() {
  if (state == READY)        return "READY";
  if (state == WAIT_NEUTRAL) return "WAIT_NEUTRAL";
  return "CONFIRMED";
}

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  pinMode(BUZZER_PIN, OUTPUT);

  lcd.init();
  lcd.backlight();
  lcd.print("HeadLink Starting");

  if (!mpu.begin()) {
    Serial.println("ERROR: MPU6050 not found! Check SDA(A4)/SCL(A5).");
    lcd.clear();
    lcd.print("MPU6050 ERROR!");
    while (true) {}
  }

  mpu.setAccelerometerRange(MPU6050_RANGE_4_G);
  mpu.setFilterBandwidth(MPU6050_BAND_21_HZ);

  Serial.println("HeadLink Ready!");
  calibrateNeutral();
}

void loop() {
  unsigned long now = millis();

  // 1. Turn off buzzer automatically when its time is up
  if (buzzerOn && (long)(now - buzzerOffTime) >= 0) {
    noTone(BUZZER_PIN);
    buzzerOn = false;
  }

  // 2. Check calibration button (active LOW, 300 ms debounce)
  if (digitalRead(BUTTON_PIN) == LOW && (now - lastButtonTime > 300)) {
    lastButtonTime = now;
    calibrateNeutral();
  }

  // 3. Read MPU6050 and run Finite State Machine every 100 ms
  if (now - lastSensorTime >= 100) {
    lastSensorTime = now;

    sensors_event_t a, g, temp;
    mpu.getEvent(&a, &g, &temp);
    tiltX = a.acceleration.x - zeroX;
    tiltY = a.acceleration.y - zeroY;

    if (state == READY) {
      // Detect dominant tilt direction: 1=Right, -1=Left, 2=Forward, 0=None
      int dir = 0;
      if (abs(tiltX) >= abs(tiltY)) {
        if (tiltX > TILT_THRESHOLD)       dir = 1;
        else if (tiltX < -TILT_THRESHOLD) dir = -1;
      } else if (tiltY > TILT_THRESHOLD) {
        dir = 2;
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
            msgIndex = (msgIndex + 1) % 4;          // Right tilt -> Next
            Serial.print("RIGHT TILT -> ");
            Serial.println(messages[msgIndex]);
            state = WAIT_NEUTRAL;
            showScreen();
          } else if (dir == -1) {
            msgIndex = (msgIndex + 3) % 4;          // Left tilt -> Previous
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
          }
        }
      }
    }
    else if (state == CONFIRMED) {
      // Show confirmed screen for 2 seconds, then wait for neutral
      if (now - stateStartTime >= 2000) {
        state = WAIT_NEUTRAL;
        showScreen();
      }
    }
    else if (state == WAIT_NEUTRAL) {
      // Unlock next command only after head returns to center
      if (abs(tiltX) < NEUTRAL_THRESHOLD && abs(tiltY) < NEUTRAL_THRESHOLD) {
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

  // 4. Print live debug info to Serial Monitor every 500 ms
  if (now - lastPrintTime >= 500) {
    lastPrintTime = now;
    Serial.print("State="); Serial.print(stateName());
    Serial.print(" | Msg="); Serial.print(messages[msgIndex]);
    Serial.print(" | tiltX="); Serial.print(tiltX, 2);
    Serial.print(" | tiltY="); Serial.println(tiltY, 2);
  }
}

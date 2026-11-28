/*
  Hand-tracking robot arm: Arduino Uno side, using a PCA9685 servo driver.

  Listens on USB serial (115200 baud) for lines like
      90,120,75,40      base,shoulder,elbow,gripper in degrees
      H                 go to the home position
  and moves four servos there smoothly.

  You can also type these lines into the Arduino Serial Monitor
  (115200 baud, "Newline") to test each servo before using the camera.

  Wiring (PCA9685 -> Uno):
      VCC -> 5V      (chip logic power only)
      GND -> GND
      SDA -> A4
      SCL -> A5
  Servos plug into PCA9685 channels 0-3 (base, shoulder, elbow, gripper).
  Servo power: a separate 5-6 V, 3 A supply on the PCA9685 V+ and GND screw
  terminal (NOT 12 V). Join that supply's GND to the Uno's GND.

  Library needed: "Adafruit PWM Servo Driver Library"
  (PlatformIO installs it from lib_deps in platformio.ini).
*/

#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_PWMServoDriver.h>

Adafruit_PWMServoDriver pwm = Adafruit_PWMServoDriver(0x40);  // default I2C address

const byte NUM = 4;
// PCA9685 channel for: base, shoulder (lift side servo), elbow (reach side servo), gripper (claw)
const byte CHANNELS[NUM] = {0, 1, 2, 3};

// Hard safety limits. The arm never goes past these, whatever the PC sends.
const int  MIN_DEG[NUM]  = {10, 50, 50, 20};
const int  MAX_DEG[NUM]  = {170, 140, 140, 85};
const int  HOME_DEG[NUM] = {90, 95, 95, 70};  // gripper 70 = open, so it doesn't keep holding things

// Pulse widths for 0 and 180 degrees. These suit SG90 servos.
// If a servo buzzes at the ends, narrow them (e.g. 600 and 2300).
const int PULSE_MIN_US = 544;
const int PULSE_MAX_US = 2400;

const unsigned long STEP_MS = 10;        // move 1 degree every 10 ms at most (~100 deg/s)
const unsigned long TIMEOUT_MS = 10000;  // no message for 10 s: go home

float current[NUM];
int target[NUM];
unsigned long lastStep = 0, lastMessage = 0;
bool timedOut = false;

char buf[32];
byte len = 0;
bool skipping = false;   // true while throwing away an oversized line

// Move one servo to an angle (0-180 degrees)
void writeAngle(byte i, int angle) {
  angle = constrain(angle, 0, 180);
  int us = map(angle, 0, 180, PULSE_MIN_US, PULSE_MAX_US);
  pwm.writeMicroseconds(CHANNELS[i], us);
}

void goHome() {
  for (byte i = 0; i < NUM; i++) target[i] = HOME_DEG[i];
}

void handleLine(char *line) {
  if (line[0] == 'H' || line[0] == 'h') {
    goHome();
    Serial.println(F("OK home"));
    return;
  }
  int vals[NUM];
  byte n = 0;
  char *tok = strtok(line, ",");
  while (tok && n < NUM) {
    vals[n++] = atoi(tok);
    tok = strtok(NULL, ",");
  }
  if (n != NUM) {
    Serial.println(F("ERR send 4 numbers: base,shoulder,elbow,gripper"));
    return;
  }
  for (byte i = 0; i < NUM; i++) target[i] = constrain(vals[i], MIN_DEG[i], MAX_DEG[i]);
}

void readSerial() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') {
      if (len > 0 && !skipping) {
        buf[len] = '\0';
        handleLine(buf);
        lastMessage = millis();
        timedOut = false;
      }
      len = 0;
      skipping = false;
    } else if (skipping) {
      // throw away the rest of the oversized line
    } else if (len < sizeof(buf) - 1) {
      buf[len++] = c;
    } else {
      skipping = true;   // line too long: ignore everything until the newline
      len = 0;
    }
  }
}

void setup() {
  Serial.begin(115200);
  Wire.begin();
  pwm.begin();
  pwm.setOscillatorFrequency(27000000);  // typical PCA9685 clock
  pwm.setPWMFreq(50);                    // 50 Hz = standard servo signal
  delay(10);

  for (byte i = 0; i < NUM; i++) {
    current[i] = HOME_DEG[i];
    target[i] = HOME_DEG[i];
    writeAngle(i, HOME_DEG[i]);
    delay(200);  // start servos one by one so the supply isn't hit all at once
  }
  lastMessage = millis();
  Serial.println(F("READY robot arm (PCA9685)"));
}

void loop() {
  readSerial();

  if (!timedOut && millis() - lastMessage > TIMEOUT_MS) {
    goHome();
    timedOut = true;
  }

  // Ease every servo one step toward its target
  if (millis() - lastStep >= STEP_MS) {
    lastStep = millis();
    for (byte i = 0; i < NUM; i++) {
      float diff = target[i] - current[i];
      if (diff > 1) diff = 1;
      if (diff < -1) diff = -1;
      if (diff != 0) {
        current[i] += diff;
        writeAngle(i, (int)current[i]);
      }
    }
  }
}

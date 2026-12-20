/*
  3D Room Scanner - Arduino Uno firmware

  A 28BYJ-48 stepper turns the head (pan) and an SG90 servo tilts an HC-SR04
  ultrasonic sensor. At each position the distance is measured and sent as
  "pan,tilt,distance" over USB serial and Bluetooth (HC-05, 38400 baud).
  A thermistor corrects the speed of sound. A 16x2 LCD shows progress.

  Serial / Bluetooth commands: U = uniform scan, A = adaptive scan, H = home, S = stop

  Yves Galindo-Rodriguez, 2026
  some debugging done with help from Claude
*/

#include <Servo.h>
#include <SoftwareSerial.h>
#include <LiquidCrystal.h>

#define AUTO_SCAN      true
#define AUTO_PERIOD_S  30
#define USE_HOMING     false
const int HALL_PIN = 7;
const int EDGE_CM = 15;

const int trigPin = 9, echoPin = 8;
const int dataPin = 2, clockPin = 3, latchPin = 4;
const int servoPin = 6;
SoftwareSerial bt(10, 11);
LiquidCrystal lcd(A1, A2, A3, A4, A5, 5);
Servo tiltServo;

const int STEPS_PER_REV = 2048;
const int tiltServoAngles[] = {80, 88, 96, 104, 112, 120, 128, 135};
const int NUM_TILTS = 8;
const int SETTLE_MS = 250;
const int FINE_PANS = 72;
const int COARSE_PANS = 36;

const float R_FIXED = 10000.0, R0 = 10000.0, BETA = 3950.0, T0 = 298.15;
const byte seq[4] = {0b0011, 0b0110, 0b1100, 0b1001};
int stepIndex = 0;
long currentSteps = 0;
const byte LED_READY = 0b001, LED_SCANNING = 0b010, LED_BT = 0b100;
byte ledBits = 0;
int16_t coarse[COARSE_PANS][NUM_TILTS];
bool stopRequested = false;
char lastCommand = 0;
unsigned long lastScanEnd = 0;
float speedOfSound = 343.0;

void writeOut(byte coils) {
  digitalWrite(latchPin, LOW);
  shiftOut(dataPin, clockPin, MSBFIRST, (ledBits << 4) | coils);
  digitalWrite(latchPin, HIGH);
}

void stepOnce(int dir, int ms) {
  stepIndex = (stepIndex + dir + 4) % 4;
  writeOut(seq[stepIndex]);
  delay(ms);
  currentSteps += dir;
}

void moveToStep(long target) {
  long total = labs(target - currentSteps);
  int dir = (target > currentSteps) ? 1 : -1;
  for (long i = 0; i < total; i++) {
    long fromEnd = min(i, total - 1 - i);
    stepOnce(dir, 4 + (int)max(0L, 8 - fromEnd));
  }
  writeOut(0);
}

long degToSteps(float deg) { return lround(deg * STEPS_PER_REV / 360.0); }

bool home() {
#if USE_HOMING
  lcd.clear(); lcd.print("Homing...");
  for (long i = 0; i < STEPS_PER_REV + 100; i++) {
    if (digitalRead(HALL_PIN) == LOW) break;
    stepOnce(1, 5);
  }
  if (digitalRead(HALL_PIN) != LOW) { writeOut(0); lcd.clear(); lcd.print("Home not found"); return false; }
  for (int i = 0; i < 40; i++) stepOnce(-1, 6);
  for (int i = 0; i < 80 && digitalRead(HALL_PIN) != LOW; i++) stepOnce(1, 15);
  writeOut(0);
  currentSteps = 0;
#endif
  return true;
}

float readTemperature() {
  long sum = 0;
  for (int i = 0; i < 10; i++) { sum += analogRead(A0); delay(5); }
  float adc = sum / 10.0;
  if (adc <= 0 || adc >= 1023) return 20.0;
  float r = R_FIXED * (1023.0 / adc - 1.0);
  float tK = 1.0 / (1.0 / T0 + log(r / R0) / BETA);
  return tK - 273.15;
}

float readDistanceCm() {
  float v[3];
  int n = 0;
  for (int i = 0; i < 3; i++) {
    digitalWrite(trigPin, LOW);  delayMicroseconds(2);
    digitalWrite(trigPin, HIGH); delayMicroseconds(10);
    digitalWrite(trigPin, LOW);
    long duration = pulseIn(echoPin, HIGH, 30000);
    if (duration > 0) v[n++] = duration * speedOfSound / 10000.0 / 2;
    delay(30);
  }
  if (n == 0) return -1;
  for (int a = 0; a < n - 1; a++)
    for (int b = 0; b < n - 1 - a; b++)
      if (v[b] > v[b + 1]) { float t = v[b]; v[b] = v[b + 1]; v[b + 1] = t; }
  return v[n / 2];
}

void sendLine(const char* text) { Serial.println(text); bt.println(text); delay(30); }

void sendReading(int pan, int tilt, float d) {
  char buf[24], dist[10];
  dtostrf(d, 1, 1, dist);
  snprintf(buf, sizeof(buf), "%d,%d,%s", pan, tilt, dist);
  Serial.println(buf);
  bt.println(buf);
  delay(25);
}

void checkCommands();

bool scanColumn(float panDeg, int serpentine, int col) {
  moveToStep(degToSteps(panDeg));
  delay(120);
  speedOfSound = 331.3 + 0.606 * readTemperature();
  lcd.clear(); lcd.print("Pan "); lcd.print((int)panDeg);
  for (int k = 0; k < NUM_TILTS; k++) {
    int idx = serpentine ? (NUM_TILTS - 1 - k) : k;
    tiltServo.write(tiltServoAngles[idx]);
    delay(SETTLE_MS);
    float d = readDistanceCm();
    sendReading((int)round(panDeg), tiltServoAngles[idx] - 90, d);
    if (col >= 0) coarse[col][idx] = (d < 0) ? -1 : (int16_t)(d * 10);
    lcd.setCursor(0, 1); lcd.print("                "); lcd.setCursor(0, 1);
    if (d < 0) lcd.print("no echo"); else { lcd.print((int)d); lcd.print(" cm"); }
    checkCommands();
    if (stopRequested) return false;
  }
  return true;
}

void beginScan(int pans) {
  stopRequested = false;
  sendLine("START");
  char cfg[16];
  snprintf(cfg, sizeof(cfg), "CFG,%d,%d", pans, NUM_TILTS);
  sendLine(cfg);
  ledBits = LED_READY | LED_SCANNING | LED_BT;
  writeOut(0);
}

void endScan() {
  lcd.clear(); lcd.print("Returning...");
  tiltServo.write(90);
  moveToStep(0);
  sendLine("END");
  ledBits = LED_READY;
  writeOut(0);
  lcd.clear(); lcd.print(stopRequested ? "Scan stopped" : "Scan complete");
  lastScanEnd = millis();
}

void runUniform() {
  beginScan(FINE_PANS);
  for (int i = 0; i < FINE_PANS && !stopRequested; i++)
    scanColumn(-180.0 + i * 360.0 / FINE_PANS, i % 2, -1);
  endScan();
}

const int MIN_ROWS = 2;
bool needsRefine(int a) {
  int b = (a + 1) % COARSE_PANS, pa = (a + COARSE_PANS - 1) % COARSE_PANS, nb = (a + 2) % COARSE_PANS;
  int bad = 0;
  for (int k = 0; k < NUM_TILTS; k++) {
    long da = coarse[a][k], db = coarse[b][k], dpa = coarse[pa][k], dnb = coarse[nb][k];
    if (da < 0 || db < 0) continue;
    long e1 = (dpa >= 0) ? labs(db - (2 * da - dpa)) : labs(db - da);
    long e2 = (dnb >= 0) ? labs(da - (2 * db - dnb)) : labs(db - da);
    if (min(e1, e2) > EDGE_CM * 10L) bad++;
  }
  return bad >= MIN_ROWS;
}

void runAdaptive() {
  beginScan(FINE_PANS);
  for (int i = 0; i < COARSE_PANS && !stopRequested; i++)
    scanColumn(-180.0 + i * 360.0 / COARSE_PANS, i % 2, i);
  int refined = 0;
  for (int i = 0; i < COARSE_PANS && !stopRequested; i++) {
    if (needsRefine(i)) {
      float mid = -180.0 + (i + 0.5) * 360.0 / COARSE_PANS;
      scanColumn(mid, refined % 2, -1);
      refined++;
    }
  }
  endScan();
}

void checkCommands() {
  char c = 0;
  if (Serial.available()) c = Serial.read();
  else if (bt.available()) c = bt.read();
  if (c == 'S' || c == 's') stopRequested = true;
  else if (strchr("UuAaHh", c) && c != 0) lastCommand = c;
}

void setup() {
  Serial.begin(9600);
  bt.begin(38400);
  pinMode(trigPin, OUTPUT);
  pinMode(echoPin, INPUT);
  pinMode(dataPin, OUTPUT);
  pinMode(clockPin, OUTPUT);
  pinMode(latchPin, OUTPUT);
  pinMode(HALL_PIN, INPUT_PULLUP);
  tiltServo.attach(servoPin);
  tiltServo.write(90);
  lcd.begin(16, 2);
  lcd.print("Scanner ready");
  ledBits = LED_READY;
  writeOut(0);
  home();
  lcd.clear(); lcd.print("Ready: U/A/H");
  lastScanEnd = millis() - (AUTO_PERIOD_S - 5) * 1000UL;
}

void loop() {
  checkCommands();
  char c = lastCommand;
  lastCommand = 0;
  if (c == 'U' || c == 'u') runUniform();
  else if (c == 'A' || c == 'a') runAdaptive();
  else if (c == 'H' || c == 'h') home();
  else if (AUTO_SCAN && millis() - lastScanEnd > AUTO_PERIOD_S * 1000UL) runUniform();
}

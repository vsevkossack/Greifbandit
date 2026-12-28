#include <ESP32Servo.h>
#include <Adafruit_NeoPixel.h>

Servo s[6];
int pos[6] = {90, 90, 90, 90, 90, 90};

// ESP32-S3 Servo-Pins
// Reale Hardware-Reihenfolge:
// Servo 0 = Greifer -> GPIO 5
// Servo 1 = Handgelenk -> GPIO 7
// Servo 2 = Ellbogen -> GPIO 6
// Servo 3 = Ellbogen 2 -> entfernt / nicht angeschlossen
// Servo 4 = Schulter -> GPIO 8
// Servo 5 = SchulterDrehen -> GPIO 9
const int SERVO_PINS[6] = {5, 7, 6, -1, 8, 9};
const int SERVO_COUNT = 6;
const int REMOVED_SERVO_INDEX = 3;
const int MOVE_STEP = 3;
const int MOTION_TICK_MS = 25;

const int AXIS_X_SERVO = 4;
const int AXIS_Y_SERVO = 5;
const int AXIS_Z_SERVO = 2;
const int WRIST_SERVO = 1;
const int ROTATION_SERVO = 3;
const int GRIPPER_SERVO = 0;

const int SERVO_SPEED_X = 2;
const int SERVO_SPEED_Y = 2;
const int SERVO_SPEED_Z = 2;
const int SERVO_SPEED_WRIST = 2;
const int SERVO_SPEED_ROT = 2;
const int SERVO_SPEED_GRIP = 2;

struct MotionState {
  int target[SERVO_COUNT];
  int speed[SERVO_COUNT];
  bool active;
  uint32_t lastUpdate;
};

MotionState motionState;

// HW-95 / Motorsteuerung (Tank-Style: links/rechts separat)
// Wähle hier freie GPIOs, die nicht in SERVO_PINS liegen.
const int MOTOR_LEFT_FWD = 10;
const int MOTOR_LEFT_BWD = 11;
const int MOTOR_RIGHT_FWD = 12;
const int MOTOR_RIGHT_BWD = 13;
const int MOTOR_LEFT_PWM = 14;
const int MOTOR_RIGHT_PWM = 15;
bool motorsStopped = false;

bool servoValid[6] = {false, false, false, false, false, false};
int activeServoCount = 0;

// ESP32-S3 onboard RGB LED on GPIO 48 (most HW678 boards use a NeoPixel-style RGB LED).
// If your specific board has a different onboard LED pin, change this value.
const int STATUS_LED_PIN = 48;
const uint16_t STATUS_LED_COUNT = 1;
const uint8_t STATUS_LED_BRIGHTNESS = 26; // ~10% of full brightness, easier on the eyes.
const uint32_t STATUS_LED_ON_MS = 50;
const uint32_t STATUS_LED_OFF_MS = 1950;
Adafruit_NeoPixel statusPixels(STATUS_LED_COUNT, STATUS_LED_PIN, NEO_GRB + NEO_KHZ800);
bool statusLedOn = false;
uint32_t lastStatusLedChange = 0;

const int FINGER_SERVO_INDEX = 0;
// Mechanischer Sicherheitsbereich des Fingers: nicht 180°! Nimm den echten
// Öffnungswert deiner Mechanik und halte dich daran.
const int FINGER_OPEN_ANGLE = 25;
const int FINGER_CLOSE_ANGLE = 110;
const int FINGER_GRIP_ANGLE = 100;
const int FINGER_STEP_SIZE = 5;
const int FINGER_STEP_DELAY_MS = 40;
const int FINGER_MAX_STEP_COUNT = 18;
const int SERVO_STEP_SIZE = 3;
const int SERVO_STEP_DELAY_MS = 25;
bool fingerClosed = false;

bool tryAttachServoAtPin(int index, int pin, int initialAngle) {
  if (pin < 0 || pin > 47) {
    Serial.printf("Servo %d: ungültiger GPIO %d\n", index, pin);
    return false;
  }

  s[index].setPeriodHertz(50);
  bool ok = s[index].attach(pin, 500, 2400);

  if (!ok) {
    Serial.printf("Servo %d an GPIO %d nicht nutzbar.\n", index, pin);
    return false;
  }

  servoValid[index] = true;
  activeServoCount++;
  pos[index] = clampServoAngle(index, initialAngle);
  s[index].write(pos[index]);
  Serial.printf("Servo %d an GPIO %d erfolgreich aktiviert.\n", index, pin);
  return true;
}

bool attachServo(int index, int initialAngle) {
  if (index < 0 || index >= SERVO_COUNT) {
    Serial.printf("Servo %d: ungültiger Index\n", index);
    return false;
  }

  const int primaryPin = SERVO_PINS[index];
  if (tryAttachServoAtPin(index, primaryPin, initialAngle)) {
    return true;
  }

  servoValid[index] = false;
  Serial.printf("Servo %d wurde auf GPIO %d nicht aktiviert; kein Fallback-GPIO konfiguriert.\n",
                index, primaryPin);
  return false;
}

bool enableServo(int index, int initialAngle) {
  if (index < 0 || index >= SERVO_COUNT || index == REMOVED_SERVO_INDEX) {
    return false;
  }
  if (servoValid[index]) {
    return true;
  }
  return attachServo(index, initialAngle);
}

void setup() {
  Serial.begin(115200);
  activeServoCount = 0;

  statusPixels.begin();
  statusPixels.setBrightness(STATUS_LED_BRIGHTNESS);
  statusPixels.clear();
  statusPixels.setPixelColor(0, statusPixels.Color(32, 128, 32));
  statusPixels.show();
  delay(300);
  statusPixels.clear();
  statusPixels.show();
  statusLedOn = false;
  lastStatusLedChange = millis();

  pinMode(MOTOR_LEFT_FWD, OUTPUT);
  pinMode(MOTOR_LEFT_BWD, OUTPUT);
  pinMode(MOTOR_RIGHT_FWD, OUTPUT);
  pinMode(MOTOR_RIGHT_BWD, OUTPUT);
  pinMode(MOTOR_LEFT_PWM, OUTPUT);
  pinMode(MOTOR_RIGHT_PWM, OUTPUT);

  analogWrite(MOTOR_LEFT_PWM, 0);
  analogWrite(MOTOR_RIGHT_PWM, 0);
  stopRobot();

  for (int i = 0; i < SERVO_COUNT; i++) {
    servoValid[i] = false;
    motionState.target[i] = pos[i];
    motionState.speed[i] = 0;
  }
  motionState.active = false;
  motionState.lastUpdate = 0;

  Serial.printf("Aktive Servos: %d von 5\n", activeServoCount);
  Serial.println("Servos bleiben deaktiviert, bis ein externer Befehl empfangen wird.");
  delay(500);
  printHelp();
}

void loop() {
  updateStatusLed();
  updateSynchronizedMotion();

  if (Serial.available() > 0) {
    String cmd = Serial.readStringUntil('\n');
    cmd.trim();
    executeCommand(cmd);
  }
}

void updateStatusLed() {
  uint32_t now = millis();
  uint32_t interval = statusLedOn ? STATUS_LED_ON_MS : STATUS_LED_OFF_MS;

  if (now - lastStatusLedChange >= interval) {
    statusLedOn = !statusLedOn;
    uint32_t color = statusLedOn ? statusPixels.Color(0, 80, 0) : statusPixels.Color(0, 0, 0);
    statusPixels.setPixelColor(0, color);
    statusPixels.show();
    lastStatusLedChange = now;
  }
}

void printHelp() {
  Serial.println("---- Servo Controller ----");
  Serial.println("Befehle:");
  Serial.println("  HOME     -> alle Servos auf 90");
  Serial.println("  START    -> Position 1");
  Serial.println("  GRAB     -> Position 2");
  Serial.println("  LIFT     -> Position 3");
  Serial.println("  DROP     -> Position 4");
  Serial.println("  SEQ      -> Servos nacheinander bewegen");
  Serial.println("  OPEN     -> Finger bis mechanisch offen");
  Serial.println("  CLOSE    -> Finger bis geschlossen");
  Serial.println("  GRIP     -> Finger kontrolliert greifen");
  Serial.println("  AUTO     -> adaptives Greifen mit sicheren Schritten");
  Serial.println("  RELEASE  -> Finger wieder offen");
  Serial.println("  P 30 60 90 120 150 90");
  Serial.println("           -> alle Servos gleichzeitig setzen");
  Serial.println("  ALL180   -> alle Servos auf max. Winkel (Servo 3 max 40)");
  Serial.println("  S 2 45   -> Servo 2 auf 45");
  Serial.println("  M 2 45   -> gleicher Befehl wie S: einzelner Motor");
  Serial.println("  DRIVE_F  -> Vorwaerts (Motor)");
  Serial.println("  DRIVE_B  -> Rueckwaerts (Motor)");
  Serial.println("  DRIVE_L  -> Links drehen (Motor)");
  Serial.println("  DRIVE_R  -> Rechts drehen (Motor)");
  Serial.println("  STOP     -> motoren aus");
  Serial.println("  KEYBOARD -> Live-Tastenmodus anzeigen");
  Serial.println("  HELP     -> Hilfe anzeigen");
  Serial.println("Live-Tastenmodus:");
  Serial.println("  Pfeil links/rechts -> X-Schiene (+/-)");
  Serial.println("  Pfeil hoch/runter -> Z-Schiene (+/-)");
  Serial.println("  W / S -> Z-Achse (+/-) (Alternative)");
  Serial.println("  R / F -> Handgelenk (+/-)");
  Serial.println("  Q / E -> Greifer drehen (+/-)");
  Serial.println("  A / D -> Greifer öffnen/schließen");
  Serial.println("-------------------------");
}

void stopRobot() {
  digitalWrite(MOTOR_LEFT_FWD, LOW);
  digitalWrite(MOTOR_LEFT_BWD, LOW);
  digitalWrite(MOTOR_RIGHT_FWD, LOW);
  digitalWrite(MOTOR_RIGHT_BWD, LOW);
  analogWrite(MOTOR_LEFT_PWM, 0);
  analogWrite(MOTOR_RIGHT_PWM, 0);
  if (!motorsStopped) {
    Serial.println("Roboter gestoppt");
    motorsStopped = true;
  }
}

void moveRobot(int leftDir, int rightDir, int speedLeft, int speedRight) {
  // leftDir / rightDir: 1 vorwaerts, -1 rueckwaerts, 0 stop
  digitalWrite(MOTOR_LEFT_FWD, leftDir == 1 ? HIGH : LOW);
  digitalWrite(MOTOR_LEFT_BWD, leftDir == -1 ? HIGH : LOW);
  digitalWrite(MOTOR_RIGHT_FWD, rightDir == 1 ? HIGH : LOW);
  digitalWrite(MOTOR_RIGHT_BWD, rightDir == -1 ? HIGH : LOW);

  analogWrite(MOTOR_LEFT_PWM, abs(speedLeft));
  analogWrite(MOTOR_RIGHT_PWM, abs(speedRight));
  motorsStopped = false;
}

void updateSynchronizedMotion() {
  if (!motionState.active) {
    return;
  }

  uint32_t now = millis();
  if (now - motionState.lastUpdate < MOTION_TICK_MS) {
    return;
  }

  motionState.lastUpdate = now;
  bool stillMoving = false;

  for (int i = 0; i < SERVO_COUNT; i++) {
    if (!servoValid[i]) {
      continue;
    }

    int diff = motionState.target[i] - pos[i];
    if (diff == 0) {
      continue;
    }

    stillMoving = true;
    int moveStep = abs(diff) < motionState.speed[i] ? abs(diff) : motionState.speed[i];
    if (diff > 0) {
      pos[i] += moveStep;
    } else {
      pos[i] -= moveStep;
    }
    s[i].write(pos[i]);
  }

  if (!stillMoving) {
    motionState.active = false;
  }

  if (motionState.active && motionState.target[FINGER_SERVO_INDEX] == pos[FINGER_SERVO_INDEX]) {
    fingerClosed = (pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE);
  }
}

void queueServoMove(int servoIndex, int targetAngle, int speed) {
  if (servoIndex < 0 || servoIndex >= SERVO_COUNT) {
    Serial.println("Servo-Index außerhalb des gültigen Bereichs.");
    return;
  }

  targetAngle = clampServoAngle(servoIndex, targetAngle);
  if (!enableServo(servoIndex, targetAngle)) {
    Serial.printf("Servo %d konnte nicht aktiviert werden.\n", servoIndex);
    return;
  }

  motionState.target[servoIndex] = targetAngle;
  pos[servoIndex] = targetAngle;
  motionState.speed[servoIndex] = constrain(speed, 1, 10);
  motionState.active = true;
}

void moveAxisServo(int servoIndex, int delta) {
  int target = clampServoAngle(servoIndex, pos[servoIndex] + delta);
  int speed = 0;

  if (servoIndex == AXIS_X_SERVO) speed = SERVO_SPEED_X;
  else if (servoIndex == AXIS_Y_SERVO) speed = SERVO_SPEED_Y;
  else if (servoIndex == AXIS_Z_SERVO) speed = SERVO_SPEED_Z;
  else if (servoIndex == WRIST_SERVO) speed = SERVO_SPEED_WRIST;
  else if (servoIndex == ROTATION_SERVO) speed = SERVO_SPEED_ROT;
  else if (servoIndex == GRIPPER_SERVO) speed = SERVO_SPEED_GRIP;

  queueServoMove(servoIndex, target, speed);
}

void printKeyboardHelp() {
  Serial.println("Live-Tastenmodus aktiv");
  Serial.println("  W / S             -> Y-Achse vor/zurueck");
  Serial.println("  A / D             -> Greifer oeffnen/schliessen");
  Serial.println("  R / F             -> Handgelenk vor/zurueck");
  Serial.println("  Q / E             -> Greifer drehen links/rechts");
  Serial.println("  Space             -> Z-Achse hoch");
  Serial.println("  Shift             -> Z-Achse runter");
  Serial.println("  Q                 -> Beenden");
  Serial.println("  H                 -> Hilfe");
}

void handleKeyCommand(char key) {
  switch (toupper((unsigned char)key)) {
    case 'W':
      moveAxisServo(AXIS_Y_SERVO, MOVE_STEP);
      Serial.println("Y-Achse +");
      break;
    case 'S':
      moveAxisServo(AXIS_Y_SERVO, -MOVE_STEP);
      Serial.println("Y-Achse -");
      break;
    case 'A':
      moveAxisServo(GRIPPER_SERVO, -MOVE_STEP);
      Serial.println("Greifer oeffnen");
      break;
    case 'D':
      moveAxisServo(GRIPPER_SERVO, MOVE_STEP);
      Serial.println("Greifer schliessen");
      break;
    case 'R':
      moveAxisServo(WRIST_SERVO, MOVE_STEP);
      Serial.println("Handgelenk +");
      break;
    case 'F':
      moveAxisServo(WRIST_SERVO, -MOVE_STEP);
      Serial.println("Handgelenk -");
      break;
    case 'Q':
      moveAxisServo(ROTATION_SERVO, -MOVE_STEP);
      Serial.println("Greifer drehen -");
      break;
    case 'E':
      moveAxisServo(ROTATION_SERVO, MOVE_STEP);
      Serial.println("Greifer drehen +");
      break;
    case ' ':
      moveAxisServo(AXIS_Z_SERVO, MOVE_STEP);
      Serial.println("Z-Achse +");
      break;
    case 'H':
      printKeyboardHelp();
      break;
    default:
      Serial.printf("Tastenbefehl ignoriert: %c\n", key);
      break;
  }
}

void executeCommand(String command) {
  if (command.length() == 0) {
    return;
  }

  command.trim();
  command.toUpperCase();

  if (command == "UP") {
    moveAxisServo(AXIS_Y_SERVO, MOVE_STEP);
    Serial.println("Y-Achse +");
    return;
  }

  if (command == "DOWN") {
    moveAxisServo(AXIS_Y_SERVO, -MOVE_STEP);
    Serial.println("Y-Achse -");
    return;
  }

  if (command == "LEFT") {
    moveAxisServo(AXIS_X_SERVO, -MOVE_STEP);
    Serial.println("X-Achse -");
    return;
  }

  if (command == "RIGHT") {
    moveAxisServo(AXIS_X_SERVO, MOVE_STEP);
    Serial.println("X-Achse +");
    return;
  }

  if (command == "SPACE") {
    moveAxisServo(AXIS_Z_SERVO, MOVE_STEP);
    Serial.println("Z-Achse +");
    return;
  }

  if (command == "SHIFT") {
    moveAxisServo(AXIS_Z_SERVO, -MOVE_STEP);
    Serial.println("Z-Achse -");
    return;
  }

  if (command.length() == 1) {
    handleKeyCommand(command.charAt(0));
    return;
  }

  if (command == "HOME") {
    setAllServos(90, 90, 90, 90, 90, 90);
    Serial.println("Home gesetzt");
    return;
  }

  if (command == "ALL180" || command == "MAX") {
    setAllServos(180, 180, 180, 180, 180, 180);
    Serial.println("Alle Servos auf Maximalwinkel gesetzt");
    return;
  }

  if (command == "START") {
    setAllServos(90, 90, 90, 90, 90, 90);
    Serial.println("Start gesetzt");
    return;
  }

  if (command == "GRAB") {
    setAllServos(30, 60, 90, 120, 150, 90);
    Serial.println("Grab gesetzt");
    return;
  }

  if (command == "LIFT") {
    setAllServos(50, 75, 110, 100, 130, 80);
    Serial.println("Lift gesetzt");
    return;
  }

  if (command == "DROP") {
    setAllServos(150, 120, 90, 60, 30, 90);
    Serial.println("Drop gesetzt");
    return;
  }

  if (command == "SEQ") {
    int seqValues[6] = {90, 90, 90, 90, 90, 90};
    moveServoSequenceDescending(seqValues, 250);
    Serial.println("Servos in Reihenfolge 9->4 nacheinander bewegt");
    return;
  }

  if (command == "OPEN") {
    moveFingerTo(FINGER_OPEN_ANGLE);
    Serial.println("Finger offen");
    return;
  }

  if (command == "CLOSE") {
    moveFingerTo(FINGER_CLOSE_ANGLE);
    Serial.println("Finger geschlossen");
    return;
  }

  if (command == "GRIP") {
    moveFingerTo(FINGER_GRIP_ANGLE);
    Serial.println("Finger greift kontrolliert zu");
    return;
  }

  if (command == "AUTO") {
    adaptiveGripFinger();
    return;
  }

  if (command == "RELEASE") {
    moveFingerTo(FINGER_OPEN_ANGLE);
    Serial.println("Finger freigegeben");
    return;
  }

  if (command == "DRIVE_F") {
    moveRobot(1, 1, 200, 200);
    Serial.println("Vorwaerts");
    return;
  }

  if (command == "DRIVE_B") {
    moveRobot(-1, -1, 200, 200);
    Serial.println("Rueckwaerts");
    return;
  }

  if (command == "DRIVE_L") {
    moveRobot(-1, 1, 180, 180);
    Serial.println("Links");
    return;
  }

  if (command == "DRIVE_R") {
    moveRobot(1, -1, 180, 180);
    Serial.println("Rechts");
    return;
  }

  if (command == "DRIVE_FL") {
    moveRobot(1, 1, 100, 200);
    Serial.println("Vorwaerts links");
    return;
  }

  if (command == "DRIVE_FR") {
    moveRobot(1, 1, 200, 100);
    Serial.println("Vorwaerts rechts");
    return;
  }

  if (command == "DRIVE_BL") {
    moveRobot(-1, -1, 100, 200);
    Serial.println("Rueckwaerts links");
    return;
  }

  if (command == "DRIVE_BR") {
    moveRobot(-1, -1, 200, 100);
    Serial.println("Rueckwaerts rechts");
    return;
  }

  if (command == "KEYBOARD") {
    printKeyboardHelp();
    return;
  }

  if (command == "STOP") {
    stopRobot();
    return;
  }

  if (command == "HELP" || command == "?") {
    printHelp();
    return;
  }

  if (command.startsWith("P ")) {
    setAllFromSerial(command);
    return;
  }

  if (command.startsWith("S ") || command.startsWith("M ")) {
    setSingleServoFromSerial(command);
    return;
  }

  Serial.println("Unbekannter Befehl");
  printHelp();
}

int clampServoAngle(int index, int angle) {
  if (index == 3) { // GPIO 7 / Servo 3
    return constrain(angle, 0, 40);
  }
  return constrain(angle, 0, 180);
}

void setAllServos(int a, int b, int c, int d, int e, int f) {
  int target[6] = {
    clampServoAngle(0, a),
    clampServoAngle(1, b),
    clampServoAngle(2, c),
    clampServoAngle(3, d),
    clampServoAngle(4, e),
    clampServoAngle(5, f)
  };

  // Alle verwendeten Servos zuerst aktivieren. Erst danach werden Winkel
  // geschrieben, damit Kanalaktivierungen nicht in die Bewegungsphase fallen.
  for (int i = 0; i < 6; i++) {
    if (i == REMOVED_SERVO_INDEX) {
      continue;
    }
    enableServo(i, target[i]);
  }

  for (int i = 0; i < 6; i++) {
    if (i == REMOVED_SERVO_INDEX) {
      continue;
    }
    moveServoSmooth(i, target[i], SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);
  }
}

void moveServoSequenceDescending(int values[6], int stepDelayMs) {
  // Reihenfolge: Servo 5 -> 4 -> 3 -> 2 -> 1 -> 0
  // Das entspricht den Pins 9, 8, 7, 6, 5, 4.
  for (int i = 5; i >= 0; i--) {
    if (!servoValid[i]) {
      continue;
    }
    int target = clampServoAngle(i, values[i]);
    moveServoSmooth(i, target, SERVO_STEP_SIZE, stepDelayMs);
    Serial.printf("Servo %d auf %d gesetzt\n", i, pos[i]);
  }
}

void moveServoSmooth(int index, int targetAngle, int stepSize, int stepDelayMs) {
  if (index < 0 || index >= SERVO_COUNT) {
    Serial.println("Servo-Index außerhalb des gültigen Bereichs.");
    return;
  }

  targetAngle = constrain(targetAngle, 0, 180);
  if (!servoValid[index]) {
    if (!enableServo(index, targetAngle)) {
      Serial.printf("Servo %d konnte nicht aktiviert werden.\n", index);
      return;
    }
    pos[index] = targetAngle;
    s[index].write(pos[index]);
    delay(50);
    s[index].write(pos[index]);
    Serial.printf("Servo %d nach Aktivierung auf %d Grad gehalten\n", index, pos[index]);
    return;
  }

  int current = pos[index];

  if (targetAngle > current) {
    for (int angle = current; angle <= targetAngle; angle += stepSize) {
      pos[index] = angle;
      s[index].write(pos[index]);
      delay(stepDelayMs);
    }
  } else {
    for (int angle = current; angle >= targetAngle; angle -= stepSize) {
      pos[index] = angle;
      s[index].write(pos[index]);
      delay(stepDelayMs);
    }
  }

  pos[index] = targetAngle;
  s[index].write(pos[index]);
}

void moveFingerTo(int targetAngle) {
  targetAngle = constrain(targetAngle, FINGER_OPEN_ANGLE, FINGER_CLOSE_ANGLE);
  moveServoSmooth(FINGER_SERVO_INDEX, targetAngle, SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);

  fingerClosed = (pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE);
  Serial.printf("Finger auf %d Grad -> %s\n",
                pos[FINGER_SERVO_INDEX],
                fingerClosed ? "gegriffen" : "offen");
}

void adaptiveGripFinger() {
  if (!servoValid[FINGER_SERVO_INDEX] &&
      !enableServo(FINGER_SERVO_INDEX, pos[FINGER_SERVO_INDEX])) {
    Serial.println("Finger-Servo konnte nicht aktiviert werden.");
    return;
  }

  int current = pos[FINGER_SERVO_INDEX];
  int target = FINGER_GRIP_ANGLE;

  Serial.println("Adaptive Greifung gestartet: sichere kleine Schritte");

  for (int step = 0; step < FINGER_MAX_STEP_COUNT; step++) {
    if (current >= target) {
      break;
    }

    current = min(current + FINGER_STEP_SIZE, target);
    pos[FINGER_SERVO_INDEX] = constrain(current, FINGER_OPEN_ANGLE, FINGER_CLOSE_ANGLE);
    s[FINGER_SERVO_INDEX].write(pos[FINGER_SERVO_INDEX]);
    Serial.printf("Finger schliesst -> %d Grad\n", pos[FINGER_SERVO_INDEX]);
    delay(FINGER_STEP_DELAY_MS);
  }

  if (pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE) {
    fingerClosed = true;
    Serial.println("Objekt sicher erfasst: Griffpunkt erreicht");
  } else {
    fingerClosed = false;
    Serial.println("Greifung abgebrochen: sicherer Endpunkt erreicht");
  }
}

void setSingleServoFromSerial(String command) {
  char buffer[64];
  command.toCharArray(buffer, sizeof(buffer));

  char *token = strtok(buffer, " ");
  if (token == NULL) {
    Serial.println("Format: S <servoIndex> <winkel>");
    return;
  }

  token = strtok(NULL, " ");
  if (token == NULL) {
    Serial.println("Format: S <servoIndex> <winkel>");
    return;
  }

  int index = atoi(token);
  token = strtok(NULL, " ");
  if (token == NULL) {
    Serial.println("Format: S <servoIndex> <winkel>");
    return;
  }

  int angle = atoi(token);

  if (index < 0 || index >= 6) {
    Serial.println("Servo-Index muss zwischen 0 und 5 liegen");
    return;
  }

  int target = clampServoAngle(index, angle);
  Serial.printf("M/S empfangen: Servo %d, Ziel %d, vorher ServoValid=%s, pos=%d\n",
                index, target, servoValid[index] ? "true" : "false", pos[index]);
  moveServoSmooth(index, target, SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);
  Serial.printf("M/S ausgeführt: Servo %d, ist %d\n", index, pos[index]);

  if (index == FINGER_SERVO_INDEX) {
    fingerClosed = (pos[index] >= FINGER_GRIP_ANGLE);
  }

  Serial.print("Servo ");
  Serial.print(index);
  Serial.print(" -> ");
  Serial.println(pos[index]);
}

void setAllFromSerial(String command) {
  char buffer[64];
  command.toCharArray(buffer, sizeof(buffer));

  char *token = strtok(buffer, " ");
  if (token == NULL) {
    Serial.println("Format: P <w1> <w2> <w3> <w4> <w5> <w6>");
    return;
  }

  int values[6] = {0, 0, 0, 0, 0, 0};
  int count = 0;

  while (token != NULL && count < 6) {
    values[count] = atoi(token);
    count++;
    token = strtok(NULL, " ");
  }

  if (count != 6) {
    Serial.println("Es müssen genau 6 Winkel angegeben werden.");
    return;
  }

  setAllServos(values[0], values[1], values[2], values[3], values[4], values[5]);
  Serial.println("Alle Servos gesetzt");
}

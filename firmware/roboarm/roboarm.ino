/*
 * Roboterarm (5 Servos) + Kettenantrieb (2 Motoren) fuer ESP32-S3 N16R8.
 * Arduino-ESP32 Core 3.x, Adafruit_NeoPixel.
 *
 * Servos laufen direkt ueber LEDC-Hardware-PWM:
 * Kanal 0..4 -> Servos, Kanal 6/7 -> Motor-PWM.
 */

#include <Adafruit_NeoPixel.h>

const int SERVO_MIN_US = 500;
const int SERVO_MAX_US = 2400;
const int SERVO_COUNT = 6;
const int REMOVED_SERVO_INDEX = 3;
const int MOVE_STEP = 3;
const int MOTION_TICK_MS = 25;

const int SERVO_PINS[6] = {5, 7, 6, -1, 8, 9};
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

struct MyServo {
  int pin = -1;

  bool attach(int p, int channel) {
    pin = p;
    return ledcAttachChannel(p, 50, 14, channel);
  }

  void write(int angle) {
    long us = map(constrain(angle, 0, 180), 0, 180,
                  SERVO_MIN_US, SERVO_MAX_US);
    ledcWrite(pin, us * 16383 / 20000);
  }
};

MyServo s[SERVO_COUNT];
int pos[SERVO_COUNT] = {90, 90, 90, 90, 90, 90};
bool servoValid[SERVO_COUNT] = {false, false, false, false, false, false};
int activeServoCount = 0;

struct MotionState {
  int target[SERVO_COUNT];
  int speed[SERVO_COUNT];
  bool active;
  uint32_t lastUpdate;
};

MotionState motionState;

const int MOTOR_LEFT_FWD = 10;
const int MOTOR_LEFT_BWD = 11;
const int MOTOR_RIGHT_FWD = 12;
const int MOTOR_RIGHT_BWD = 13;
const int MOTOR_LEFT_PWM = 14;
const int MOTOR_RIGHT_PWM = 15;
const int MOTOR_LEFT_CHANNEL = 6;
const int MOTOR_RIGHT_CHANNEL = 7;
bool motorsStopped = false;

const int STATUS_LED_PIN = 48;
const uint16_t STATUS_LED_COUNT = 1;
const uint8_t STATUS_LED_BRIGHTNESS = 26;
const uint32_t STATUS_LED_ON_MS = 50;
const uint32_t STATUS_LED_OFF_MS = 1950;
Adafruit_NeoPixel statusPixels(STATUS_LED_COUNT, STATUS_LED_PIN,
                               NEO_GRB + NEO_KHZ800);
bool statusLedOn = false;
uint32_t lastStatusLedChange = 0;

const int FINGER_SERVO_INDEX = 0;
const int FINGER_OPEN_ANGLE = 25;
const int FINGER_CLOSE_ANGLE = 110;
const int FINGER_GRIP_ANGLE = 100;
const int FINGER_STEP_SIZE = 5;
const int FINGER_STEP_DELAY_MS = 40;
const int FINGER_MAX_STEP_COUNT = 18;
const int SERVO_STEP_SIZE = 3;
const int SERVO_STEP_DELAY_MS = 25;
bool fingerClosed = false;

int clampServoAngle(int index, int angle);
bool enableServo(int index, int initialAngle);
void stopRobot();
void updateSynchronizedMotion();
void moveServoSmooth(int index, int targetAngle, int stepSize,
                     int stepDelayMs);
void setAllServos(int a, int b, int c, int d, int e, int f);
void printHelp();
void printKeyboardHelp();

bool tryAttachServoAtPin(int index, int pin, int initialAngle) {
  if (pin < 0 || pin > 47) {
    Serial.printf("Servo %d: ungueltiger GPIO %d\n", index, pin);
    return false;
  }

  int channel = index < REMOVED_SERVO_INDEX ? index : index - 1;
  if (!s[index].attach(pin, channel)) {
    Serial.printf("Servo %d an GPIO %d nicht nutzbar.\n", index, pin);
    return false;
  }

  servoValid[index] = true;
  activeServoCount++;
  pos[index] = clampServoAngle(index, initialAngle);
  motionState.target[index] = pos[index];
  s[index].write(pos[index]);
  Serial.printf("Servo %d an GPIO %d erfolgreich aktiviert.\n", index, pin);
  return true;
}

bool attachServo(int index, int initialAngle) {
  if (index < 0 || index >= SERVO_COUNT) {
    Serial.printf("Servo %d: ungueltiger Index\n", index);
    return false;
  }

  int primaryPin = SERVO_PINS[index];
  if (tryAttachServoAtPin(index, primaryPin, initialAngle)) {
    return true;
  }

  servoValid[index] = false;
  Serial.printf("Servo %d wurde auf GPIO %d nicht aktiviert.\n",
                index, primaryPin);
  return false;
}

bool enableServo(int index, int initialAngle) {
  if (index < 0 || index >= SERVO_COUNT ||
      index == REMOVED_SERVO_INDEX) {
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
  ledcAttachChannel(MOTOR_LEFT_PWM, 1000, 8, MOTOR_LEFT_CHANNEL);
  ledcAttachChannel(MOTOR_RIGHT_PWM, 1000, 8, MOTOR_RIGHT_CHANNEL);
  stopRobot();

  for (int i = 0; i < SERVO_COUNT; i++) {
    servoValid[i] = false;
    motionState.target[i] = pos[i];
    motionState.speed[i] = 0;
  }
  motionState.active = false;
  motionState.lastUpdate = 0;

  Serial.printf("Aktive Servos: %d von 5\n", activeServoCount);
  Serial.println("Servos bleiben deaktiviert, bis ein Befehl empfangen wird.");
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
    uint32_t color = statusLedOn ? statusPixels.Color(0, 80, 0)
                                 : statusPixels.Color(0, 0, 0);
    statusPixels.setPixelColor(0, color);
    statusPixels.show();
    lastStatusLedChange = now;
  }
}

void printHelp() {
  Serial.println("---- Servo Controller ----");
  Serial.println("HOME START GRAB LIFT DROP SEQ");
  Serial.println("OPEN CLOSE GRIP AUTO RELEASE");
  Serial.println("P 30 60 90 120 150 90");
  Serial.println("ALL180 | S 2 45 | M 2 45");
  Serial.println("DRIVE_F/B/L/R/FL/FR/BL/BR | STOP");
  Serial.println("KEYBOARD | HELP");
  printKeyboardHelp();
  Serial.println("-------------------------");
}

void printKeyboardHelp() {
  Serial.println("W/S: Schulter drehen");
  Serial.println("LEFT/RIGHT: Schulter");
  Serial.println("A/D: Greifer oeffnen/schliessen");
  Serial.println("R/F: Handgelenk");
  Serial.println("SPACE/SHIFT: Ellbogen");
  Serial.println("Q/E: Greifer drehen (Servo 3 entfernt)");
  Serial.println("H: Hilfe");
}

void stopRobot() {
  digitalWrite(MOTOR_LEFT_FWD, LOW);
  digitalWrite(MOTOR_LEFT_BWD, LOW);
  digitalWrite(MOTOR_RIGHT_FWD, LOW);
  digitalWrite(MOTOR_RIGHT_BWD, LOW);
  ledcWrite(MOTOR_LEFT_PWM, 0);
  ledcWrite(MOTOR_RIGHT_PWM, 0);
  if (!motorsStopped) {
    Serial.println("Roboter gestoppt");
    motorsStopped = true;
  }
}

void moveRobot(int leftDir, int rightDir, int speedLeft, int speedRight) {
  digitalWrite(MOTOR_LEFT_FWD, leftDir == 1 ? HIGH : LOW);
  digitalWrite(MOTOR_LEFT_BWD, leftDir == -1 ? HIGH : LOW);
  digitalWrite(MOTOR_RIGHT_FWD, rightDir == 1 ? HIGH : LOW);
  digitalWrite(MOTOR_RIGHT_BWD, rightDir == -1 ? HIGH : LOW);
  ledcWrite(MOTOR_LEFT_PWM, abs(speedLeft));
  ledcWrite(MOTOR_RIGHT_PWM, abs(speedRight));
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
    int step = min(abs(diff), motionState.speed[i]);
    pos[i] += diff > 0 ? step : -step;
    s[i].write(pos[i]);
  }

  if (!stillMoving) {
    motionState.active = false;
  }
  if (motionState.target[FINGER_SERVO_INDEX] == pos[FINGER_SERVO_INDEX]) {
    fingerClosed = pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE;
  }
}

void queueServoMove(int servoIndex, int targetAngle, int speed) {
  if (servoIndex < 0 || servoIndex >= SERVO_COUNT) {
    Serial.println("Servo-Index ausserhalb des gueltigen Bereichs.");
    return;
  }
  targetAngle = clampServoAngle(servoIndex, targetAngle);
  if (!enableServo(servoIndex, targetAngle)) {
    Serial.printf("Servo %d konnte nicht aktiviert werden.\n", servoIndex);
    return;
  }
  motionState.target[servoIndex] = targetAngle;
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

void handleKeyCommand(char key) {
  switch (toupper((unsigned char)key)) {
    case 'W': moveAxisServo(AXIS_Y_SERVO, MOVE_STEP); break;
    case 'S': moveAxisServo(AXIS_Y_SERVO, -MOVE_STEP); break;
    case 'A': moveAxisServo(GRIPPER_SERVO, -MOVE_STEP); break;
    case 'D': moveAxisServo(GRIPPER_SERVO, MOVE_STEP); break;
    case 'R': moveAxisServo(WRIST_SERVO, MOVE_STEP); break;
    case 'F': moveAxisServo(WRIST_SERVO, -MOVE_STEP); break;
    case 'Q': moveAxisServo(ROTATION_SERVO, -MOVE_STEP); break;
    case 'E': moveAxisServo(ROTATION_SERVO, MOVE_STEP); break;
    case 'H': printKeyboardHelp(); break;
    default:
      Serial.printf("Tastenbefehl ignoriert: %c\n", key);
      break;
  }
}

void executeCommand(String command) {
  command.trim();
  command.toUpperCase();
  if (command.length() == 0) {
    return;
  }

  if (command == "UP") moveAxisServo(AXIS_Y_SERVO, MOVE_STEP);
  else if (command == "DOWN") moveAxisServo(AXIS_Y_SERVO, -MOVE_STEP);
  else if (command == "LEFT") moveAxisServo(AXIS_X_SERVO, -MOVE_STEP);
  else if (command == "RIGHT") moveAxisServo(AXIS_X_SERVO, MOVE_STEP);
  else if (command == "SPACE") moveAxisServo(AXIS_Z_SERVO, MOVE_STEP);
  else if (command == "SHIFT") moveAxisServo(AXIS_Z_SERVO, -MOVE_STEP);
  else if (command.length() == 1) handleKeyCommand(command.charAt(0));
  else if (command == "HOME") setAllServos(90, 90, 90, 90, 90, 90);
  else if (command == "START") setAllServos(90, 90, 90, 90, 90, 90);
  else if (command == "GRAB") setAllServos(30, 60, 90, 120, 150, 90);
  else if (command == "LIFT") setAllServos(50, 75, 110, 100, 130, 80);
  else if (command == "DROP") setAllServos(150, 120, 90, 60, 30, 90);
  else if (command == "ALL180" || command == "MAX")
    setAllServos(180, 180, 180, 180, 180, 180);
  else if (command == "SEQ") {
    int values[6] = {90, 90, 90, 90, 90, 90};
    for (int i = 5; i >= 0; i--) {
      if (!servoValid[i]) continue;
      moveServoSmooth(i, clampServoAngle(i, values[i]),
                      SERVO_STEP_SIZE, 250);
    }
  } else if (command == "OPEN") moveFingerTo(FINGER_OPEN_ANGLE);
  else if (command == "CLOSE") moveFingerTo(FINGER_CLOSE_ANGLE);
  else if (command == "GRIP") moveFingerTo(FINGER_GRIP_ANGLE);
  else if (command == "RELEASE") moveFingerTo(FINGER_OPEN_ANGLE);
  else if (command == "AUTO") {
    if (!servoValid[FINGER_SERVO_INDEX] &&
        !enableServo(FINGER_SERVO_INDEX, pos[FINGER_SERVO_INDEX])) {
      Serial.println("Finger-Servo konnte nicht aktiviert werden.");
      return;
    }
    int current = pos[FINGER_SERVO_INDEX];
    for (int step = 0;
         step < FINGER_MAX_STEP_COUNT && current < FINGER_GRIP_ANGLE;
         step++) {
      current = min(current + FINGER_STEP_SIZE, FINGER_GRIP_ANGLE);
      pos[FINGER_SERVO_INDEX] =
          constrain(current, FINGER_OPEN_ANGLE, FINGER_CLOSE_ANGLE);
      s[FINGER_SERVO_INDEX].write(pos[FINGER_SERVO_INDEX]);
      delay(FINGER_STEP_DELAY_MS);
    }
    motionState.target[FINGER_SERVO_INDEX] = pos[FINGER_SERVO_INDEX];
    fingerClosed = pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE;
  } else if (command == "DRIVE_F") moveRobot(1, 1, 200, 200);
  else if (command == "DRIVE_B") moveRobot(-1, -1, 200, 200);
  else if (command == "DRIVE_L") moveRobot(-1, 1, 180, 180);
  else if (command == "DRIVE_R") moveRobot(1, -1, 180, 180);
  else if (command == "DRIVE_FL") moveRobot(1, 1, 100, 200);
  else if (command == "DRIVE_FR") moveRobot(1, 1, 200, 100);
  else if (command == "DRIVE_BL") moveRobot(-1, -1, 100, 200);
  else if (command == "DRIVE_BR") moveRobot(-1, -1, 200, 100);
  else if (command == "STOP") stopRobot();
  else if (command == "KEYBOARD") printKeyboardHelp();
  else if (command == "HELP" || command == "?") printHelp();
  else if (command.startsWith("P ")) {
    int v[6];
    if (sscanf(command.c_str(), "P %d %d %d %d %d %d",
               &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) == 6) {
      setAllServos(v[0], v[1], v[2], v[3], v[4], v[5]);
    } else {
      Serial.println("Es muessen genau 6 Winkel angegeben werden.");
    }
  } else if (command.startsWith("S ") || command.startsWith("M ")) {
    int index, angle;
    char cmd;
    if (sscanf(command.c_str(), "%c %d %d", &cmd, &index, &angle) == 3 &&
        index >= 0 && index < SERVO_COUNT &&
        index != REMOVED_SERVO_INDEX) {
      moveServoSmooth(index, clampServoAngle(index, angle),
                      SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);
    } else {
      Serial.println("Format: S <servoIndex> <winkel>");
    }
  } else {
    Serial.println("Unbekannter Befehl");
    printHelp();
  }
}

int clampServoAngle(int index, int angle) {
  if (index == REMOVED_SERVO_INDEX) {
    return constrain(angle, 0, 40);
  }
  return constrain(angle, 0, 180);
}

void setAllServos(int a, int b, int c, int d, int e, int f) {
  int target[6] = {a, b, c, d, e, f};
  for (int i = 0; i < SERVO_COUNT; i++) {
    if (i != REMOVED_SERVO_INDEX) {
      enableServo(i, clampServoAngle(i, target[i]));
    }
  }
  for (int i = 0; i < SERVO_COUNT; i++) {
    if (i != REMOVED_SERVO_INDEX) {
      moveServoSmooth(i, clampServoAngle(i, target[i]),
                      SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);
    }
  }
}

void moveServoSmooth(int index, int targetAngle, int stepSize,
                     int stepDelayMs) {
  if (index < 0 || index >= SERVO_COUNT) {
    Serial.println("Servo-Index ausserhalb des gueltigen Bereichs.");
    return;
  }
  targetAngle = constrain(targetAngle, 0, 180);
  if (!servoValid[index]) {
    if (!enableServo(index, targetAngle)) {
      Serial.printf("Servo %d konnte nicht aktiviert werden.\n", index);
      return;
    }
    delay(50);
    return;
  }

  motionState.target[index] = targetAngle;
  int step = targetAngle > pos[index] ? stepSize : -stepSize;
  while (pos[index] != targetAngle) {
    if (abs(targetAngle - pos[index]) <= stepSize) {
      pos[index] = targetAngle;
    } else {
      pos[index] += step;
    }
    s[index].write(pos[index]);
    delay(stepDelayMs);
  }
}

void moveFingerTo(int targetAngle) {
  targetAngle = constrain(targetAngle, FINGER_OPEN_ANGLE,
                          FINGER_CLOSE_ANGLE);
  moveServoSmooth(FINGER_SERVO_INDEX, targetAngle,
                  SERVO_STEP_SIZE, SERVO_STEP_DELAY_MS);
  fingerClosed = pos[FINGER_SERVO_INDEX] >= FINGER_GRIP_ANGLE;
}

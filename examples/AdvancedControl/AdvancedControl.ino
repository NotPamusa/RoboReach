/*
 * AdvancedControl.ino
 *
 * The full RoboReach API on a three motor ROV:
 *
 *   - button commands AND analog joystick axes, blended into motor power
 *   - per motor calibration caps from the website (maxThrust)
 *   - your own telemetry readings and log messages on the pilot page
 *
 * Motor layout assumed here (adapt it to your ROV):
 *   A = left horizontal thruster
 *   B = right horizontal thruster
 *   C = vertical thruster
 *
 * Motor drive is left as Serial prints. Replace setMotor() with real PWM
 * for your ESCs or motor drivers.
 */

#include <RoboReach.h>

// --- CONFIGURATION ---
const char* WIFI_SSID     = "YourWiFiName";
const char* WIFI_PASSWORD = "YourWiFiPassword";
const char* ROV_TOKEN     = "SecretTokenHere"; // from the RoboReach website

// The begin function also allows to specify a relay host and port.
// By default, it connects to the roboreach.udg.edu relay (only touch if you know what you're doing).
// RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN, "192.168.X.X", 3001);
// ---------------------

// What the pilot's BUTTONS are asking for, each -1, 0 or 1. The joystick
// axes are read live from the library instead, so they need no variables.
float buttonSurge = 0;  // forward (+) / backward (-)
float buttonHeave = 0;  // up (+) / down (-)
float buttonTurn  = 0;  // right (+) / left (-)

// How often we send our own telemetry. Keep it modest, a few per second max.
const unsigned long MY_TELEMETRY_MS = 2000;
unsigned long lastMyTelemetry = 0;

void setup() {
  Serial.begin(115200);

  // Set up your motor pins here.

  RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN);
  RoboReach.log("AdvancedControl sketch ready");
}

void loop() {
  RoboReach.update();

  // 1. Button commands set the button targets. Each command arrives once
  //    when pressed, and "stop" arrives once when released (or automatically
  //    if the connection is lost).
  if (RoboReach.available()) {
    String command = RoboReach.read();

    if (command == "forward")  { buttonSurge =  1; }
    if (command == "backward") { buttonSurge = -1; }
    if (command == "left")     { buttonTurn  = -1; }
    if (command == "right")    { buttonTurn  =  1; }
    if (command == "up")       { buttonHeave =  1; }
    if (command == "down")     { buttonHeave = -1; }
    if (command == "stop")     { buttonSurge = 0; buttonHeave = 0; buttonTurn = 0; }
  }

  // 2. Blend buttons and joystick. Axes read 0 when no joystick is in use,
  //    so button-only pilots are unaffected, and a released joystick
  //    contributes nothing.
  float surge = buttonSurge + RoboReach.axis("x");    // forward / backward
  float heave = buttonHeave + RoboReach.axis("z");    // rise / dive
  float turn  = buttonTurn  + RoboReach.axis("yaw");  // turn

  // 3. Mix the movement into per motor power. Turning adds thrust on one
  //    side and removes it on the other, like a tank.
  float motorA = constrain(surge + turn, -1.0, 1.0);   // left
  float motorB = constrain(surge - turn, -1.0, 1.0);   // right
  float motorC = constrain(heave,        -1.0, 1.0);   // vertical

  // 4. Apply the calibration caps the pilot set on the website, so a strong
  //    motor can be held back until the ROV drives straight.
  setMotor('A', motorA * RoboReach.maxThrust("A"));
  setMotor('B', motorB * RoboReach.maxThrust("B"));
  setMotor('C', motorC * RoboReach.maxThrust("C"));

  // 5. Send our own telemetry to the pilot page. Any name works: if you add
  //    a depth or temperature sensor later, just pick a new name.
  if (millis() - lastMyTelemetry > MY_TELEMETRY_MS) {
    lastMyTelemetry = millis();
    RoboReach.send("free_heap_kb", ESP.getFreeHeap() / 1024.0);
  }
}

// Drive one motor at a power between -1.0 (full reverse) and 1.0 (full
// ahead). Replace the print with real PWM writes for your hardware.
void setMotor(char id, float power) {
  // Only print when something is actually moving, to keep the monitor calm.
  if (power != 0) {
    Serial.printf("[motor %c] power %.2f (stub)\n", id, power);
  }
}

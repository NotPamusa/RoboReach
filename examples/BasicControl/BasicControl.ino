/*
 * BasicControl.ino
 *
 * The simplest possible RoboReach firmware. The library handles WiFi, the
 * connection to the pilot website and all the safety plumbing. Your job is
 * the robotics: read the pilot's command and drive your motors.
 *
 * Commands arrive as simple words. The website buttons send these seven by
 * default: "forward", "backward", "left", "right", "up", "down", "stop".
 *
 * Motor layout used in this example (adapt to your build):
 *   Motor A -- left horizontal thruster  (motor id "A")
 *   Motor B -- right horizontal thruster (motor id "B")
 *   Motor C -- vertical thruster         (motor id "C")
 *
 * The pilot can cap each motor's maximum power with the calibration sliders
 * on the HUD. When a slider moves, the website sends a motor_limit message
 * (protocol section 3.3). The library receives it automatically and stores
 * the new cap; you read it with RoboReach.maxThrust("A"). Always multiply
 * your raw motor power by the cap before writing PWM so the calibration
 * takes effect immediately.
 */

#include <RoboReach.h>

// --- CONFIGURATION ---
const char *WIFI_SSID = "YourWiFiName";
const char *WIFI_PASSWORD = "YourWiFiPassword";
const char *ROV_TOKEN = "SecretTokenHere"; // from the RoboReach website.

// The begin function also allows to specify a relay host and port.
// By default, it connects to the roboreach.udg.edu relay (only touch if you
// know what you're doing). RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN,
// "192.168.X.X", 3001);
// ---------------------

// --- MOTOR PINS (LEDC / PWM) ---
// Replace these with the GPIO numbers connected to your ESC or motor driver.
const int PIN_MOTOR_A = 16; // left horizontal
const int PIN_MOTOR_B = 17; // right horizontal
const int PIN_MOTOR_C = 18; // vertical
// ---------------------------------

// Write a motor output in the range -1.0 (full reverse) to +1.0 (full ahead).
// This maps the value to a 16-bit LEDC duty cycle and writes it to the given
// pin. Replace this function body with the calls your ESC library expects.
void writePWM(int pin, float power) {
  // Clamp to the valid range so a stray value never over-drives an ESC.
  power = constrain(power, -1.0f, 1.0f);

  // Simple linear mapping: -1.0 -> 0, 0.0 -> 32768, +1.0 -> 65535.
  // Many ESCs expect a 1000-2000 us pulse instead -- adapt as needed.
  int duty = (int)((power + 1.0f) * 0.5f * 65535.0f);
  ledcWrite(pin, duty);
}

void setup() {
  Serial.begin(115200);

  // Configure LEDC PWM channels for each motor pin.
  // Adjust frequency (50 Hz suits most hobby ESCs) and resolution to match
  // your hardware. Call ledcAttach before writing any duty cycle.
  ledcAttach(PIN_MOTOR_A, 50, 16);
  ledcAttach(PIN_MOTOR_B, 50, 16);
  ledcAttach(PIN_MOTOR_C, 50, 16);

  RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN);
}

void loop() {
  // Keep the connection alive. Call this every loop, always.
  RoboReach.update();

  // Read the pilot's motor thrust caps. The library updates these whenever
  // the pilot adjusts a calibration slider (protocol motor_limit, section 3.3).
  // All caps default to 1.0 (full power) until the pilot changes them.
  float capA = RoboReach.maxThrust("A"); // left horizontal -- 0.0 to 1.0
  float capB = RoboReach.maxThrust("B"); // right horizontal -- 0.0 to 1.0
  float capC = RoboReach.maxThrust("C"); // vertical         -- 0.0 to 1.0

  // available() is true when the pilot pressed or released a button.
  if (RoboReach.available()) {
    String command = RoboReach.read();
    Serial.println("Pilot says: " + command);

    // Apply the thrust cap when writing each motor. Multiply the raw power
    // value by the cap so the pilot's calibration slider takes immediate
    // effect.
    if (command == "forward") {
      writePWM(PIN_MOTOR_A, 1.0f * capA); // left motor ahead
      writePWM(PIN_MOTOR_B, 1.0f * capB); // right motor ahead
    }
    if (command == "backward") {
      writePWM(PIN_MOTOR_A, -1.0f * capA);
      writePWM(PIN_MOTOR_B, -1.0f * capB);
    }
    if (command == "left") {
      writePWM(PIN_MOTOR_A, -0.6f * capA); // reverse left, forward right
      writePWM(PIN_MOTOR_B, 0.6f * capB);
    }
    if (command == "right") {
      writePWM(PIN_MOTOR_A, 0.6f * capA);
      writePWM(PIN_MOTOR_B, -0.6f * capB);
    }
    if (command == "up") {
      writePWM(PIN_MOTOR_C, 1.0f * capC);
    }
    if (command == "down") {
      writePWM(PIN_MOTOR_C, -1.0f * capC);
    }

    // "stop" also arrives automatically if the connection is lost (failsafe).
    if (command == "stop") {
      writePWM(PIN_MOTOR_A, 0.0f);
      writePWM(PIN_MOTOR_B, 0.0f);
      writePWM(PIN_MOTOR_C, 0.0f);
    }
  }
}

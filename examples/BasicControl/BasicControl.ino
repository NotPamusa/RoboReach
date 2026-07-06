/*
 * BasicControl.ino
 *
 * The simplest possible RoboReach firmware. The library handles WiFi, the
 * connection to the pilot website and all the safety plumbing. Your job is
 * the robotics: read the pilot's command and drive your motors.
 *
 * Commands arrive as simple words. The website buttons send these seven by
 * default: "forward", "backward", "left", "right", "up", "down", "stop".
 */

#include <RoboReach.h>

// --- CONFIGURATION ---
// Fill these in with your own details:
const char *WIFI_SSID = "YourWiFiName";
const char *WIFI_PASSWORD = "YourWiFiPassword";
const char *ROV_TOKEN = "paste-your-token-here"; // from the RoboReach website
// ---------------------

void setup() {
  Serial.begin(115200);

  // Set up your motor pins here.

  RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN);
}

void loop() {
  // Keep the connection alive. Call this every loop, always.
  RoboReach.update();

  // available() is true when the pilot pressed or released a button.
  if (RoboReach.available()) {
    String command = RoboReach.read();
    Serial.println("Pilot says: " + command);

    // Write your motor logic for each command:
    if (command == "forward") { /* both horizontal motors ahead   */
    }
    if (command == "backward") { /* both horizontal motors reverse */
    }
    if (command == "left") { /* turn left                      */
    }
    if (command == "right") { /* turn right                     */
    }
    if (command == "up") { /* vertical motor up              */
    }
    if (command == "down") { /* vertical motor down            */
    }

    // "stop" also arrives automatically if the connection is lost.
    if (command == "stop") { /* all motors off                 */
    }
  }
}

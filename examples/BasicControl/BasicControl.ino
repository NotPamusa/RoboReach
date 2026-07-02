// BasicControl.ino
// This is the only file students need to edit.

#include <RoboReach.h>

// --- CONFIGURATION ---
// Fill these in with your own details:
const char* WIFI_SSID     = "YourWiFiName";
const char* WIFI_PASSWORD = "YourWiFiPassword";
const char* ROV_TOKEN     = "paste-your-token-here"; // from the RoboReach website
// ---------------------

void setup() {
  Serial.begin(115200);
  RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN);
}

void loop() {
  RoboReach.update(); // always call this first

  if (RoboReach.available()) {
    String command = RoboReach.read();

    // Write your motor logic here:
    if (command == "forward") { /* move forward */ }
    if (command == "stop")    { /* stop motors  */ }
  }
}
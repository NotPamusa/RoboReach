/*
 * CameraStream.ino
 *
 * Streams first-person video from the ROV's ESP32-CAM to the pilot website.
 * Flash THIS sketch to the AI-Thinker ESP32-CAM board, and flash your motor
 * sketch (BasicControl or AdvancedControl) to the main ESP32 board. They are
 * two separate chips that share ONE ROV token: that token is what pairs the
 * video and the controls to the same ROV on the website.
 *
 * There is nothing to write here. The library brings up the camera, connects
 * to the pilot site, and streams JPEG frames for you. Just fill in your
 * details below and upload.
 *
 * Board settings in the Arduino IDE: "AI Thinker ESP32-CAM". The camera needs
 * PSRAM, which this board has, so leave PSRAM enabled if the option appears.
 */

#include <RoboReach.h>

// --- CONFIGURATION ---
const char* WIFI_SSID     = "YourWiFiName";
const char* WIFI_PASSWORD = "YourWiFiPassword";
const char* ROV_TOKEN     = "SecretTokenHere"; // from the RoboReach website

// The begin function also allows to specify a relay host and port.
// By default, it connects to the RoboReach.udg.edu relay (only touch if you know what you're doing).
// RoboReach.begin(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN, "192.168.X.X", 3001);
// ---------------------

void setup() {
  Serial.begin(115200);

  // Optional: tune the stream before starting. Lower quality numbers mean a
  // sharper (but heavier) picture; more fps means smoother (but heavier) video.
  // The defaults (quality 12, 12 fps at VGA) suit most classroom WiFi.
  //   RoboReach.cameraQuality(12);
  //   RoboReach.cameraFrameRate(15);

  // Bring up the camera and connect to the pilot website. This is the camera
  // twin of RoboReach.begin(): same idea, but it streams video instead of
  // taking drive commands.
  RoboReach.beginCamera(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN);

  // Developing against a relay on your own network? Use the host/port form,
  // exactly like the motor sketch does:
  //   RoboReach.beginCamera(WIFI_SSID, WIFI_PASSWORD, ROV_TOKEN,
  //                         "192.168.1.50", 3001);
}

void loop() {
  // Keep streaming. Call this every loop, always: it captures each frame and
  // sends it. There is nothing else the camera board has to do.
  RoboReach.update();
}

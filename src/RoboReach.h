/*
 * RoboReach.h
 *
 * Arduino library that connects an ESP32 or ESP8266 ROV to the RoboReach
 * relay so students can pilot it from the web app. It hides everything that
 * is not robotics: WiFi, the WebSocket, JSON parsing, registration, ping
 * replies, heartbeats and the safety failsafe all live in here.
 *
 * The student-facing API is deliberately Serial-like:
 *
 *   RoboReach.begin(ssid, password, token);
 *   RoboReach.update();                     // call every loop()
 *   if (RoboReach.available()) {
 *     String command = RoboReach.read();    // "forward", "stop", ...
 *   }
 *
 * The same library also drives the ROV's second board, an ESP32-CAM. The
 * camera role needs the ESP32 camera driver and PSRAM, so it only runs on an
 * ESP32-CAM (calling beginCamera() on another chip prints a clear error
 * instead of streaming). A camera sketch is just as short, it only swaps
 * begin() for beginCamera():
 *
 *   RoboReach.beginCamera(ssid, password, token);  // same ROV token
 *   RoboReach.update();                             // captures + streams JPEG
 *
 * Protocol reference: documentation/ws-communication/protocol.md in the
 * main RoboReach repository. This library implements the "rov" role for the
 * motor board and the "rovCam" role for the camera board. The video design is
 * documented in documentation/video/esp32_cam_design.md (MJPEG over the relay).
 */

#pragma once

#include <WebSocketsClient.h>
#include <ArduinoJson.h>

// Each chip family ships its WiFi API under a different header. On the
// ESP8266 core the file is ESP8266WiFi.h; a plain <WiFi.h> there would pick
// up the unrelated Arduino WiFi shield library instead.
#if defined(ESP8266)
#include <ESP8266WiFi.h>
#else
#include <WiFi.h>
// Update.h provides the flash-write API OTA uses (Update.begin/write/end).
// ESP8266 has its own Updater API, but OTA is ESP32-only in this library
// (see documentation/ws-communication/ota_design.md for why), so this header
// is only ever pulled in on the ESP32 build.
#include <Update.h>
#endif


// ── Tunable constants ────────────────────────────────────────────────────────
// All of these can be overridden by defining them in the sketch before
// including RoboReach.h. The defaults match the protocol spec.

// Default relay server. Students never type this: it is baked into the
// library so a sketch only needs WiFi credentials and the ROV token.
// This is the public RoboReach relay at UdG. The begin()/beginCamera()
// overload with an explicit host and port lets developers point at a LAN
// relay instead, for local development.
#ifndef ROBOREACH_DEFAULT_HOST
#define ROBOREACH_DEFAULT_HOST "roboreach.udg.edu"
#endif
#ifndef ROBOREACH_DEFAULT_PORT
#define ROBOREACH_DEFAULT_PORT 443
#endif

// Protocol version sent in the register message.
#ifndef ROBOREACH_PROTOCOL_VERSION
#define ROBOREACH_PROTOCOL_VERSION 1
#endif

// Safety failsafe: if no message of any kind has arrived for this long
// while the ROV is being driven, the library acts as if a "stop" command
// had arrived. The browser pings every ~250 ms, so 1000 ms only trips when
// the pilot is genuinely gone (spec section 5.1).
#ifndef ROBOREACH_FAILSAFE_MS
#define ROBOREACH_FAILSAFE_MS 1000
#endif

// Liveness fallback: send a bare heartbeat when nothing else has gone out
// for this long (spec section 4.6).
#ifndef ROBOREACH_HEARTBEAT_MS
#define ROBOREACH_HEARTBEAT_MS 5000
#endif

// How often the library reports its automatic telemetry (rssi and uptime).
// Kept modest: this is an ESP32 on shared classroom WiFi.
#ifndef ROBOREACH_TELEMETRY_MS
#define ROBOREACH_TELEMETRY_MS 2000
#endif

// How often the relay connection is retried after it drops.
#ifndef ROBOREACH_RECONNECT_MS
#define ROBOREACH_RECONNECT_MS 5000
#endif

// Motor limit slots. Motor ids are single letters starting at 'A', so 8
// slots cover motors A through H, more than any classroom ROV needs.
#define ROBOREACH_MAX_MOTORS 8

// ── OTA constants (ESP32 motor board only) ───────────────────────────────────
// See documentation/ws-communication/ota_design.md for the full design. A
// privileged uploader streams a firmware image as binary WS frames, one
// chunk at a time, waiting for an ota_ack before sending the next.

// Largest single binary frame update() will accept as a firmware chunk.
// Chosen to stay well under a Wi-Fi packet and give a steady ack cadence
// without spamming JSON acks for tiny chunks; ota-push.ts sends chunks this
// size (or smaller for the final one).
#ifndef ROBOREACH_OTA_MAX_CHUNK
#define ROBOREACH_OTA_MAX_CHUNK 4096
#endif

// If no further chunk arrives within this long after the last one, the
// transfer is assumed abandoned (a killed uploader script, a dropped
// connection) and is aborted so the board returns to normal piloting
// instead of getting stuck mid-flash forever.
#ifndef ROBOREACH_OTA_CHUNK_TIMEOUT_MS
#define ROBOREACH_OTA_CHUNK_TIMEOUT_MS 10000
#endif

// ── Camera constants (ESP32-CAM board only) ──────────────────────────────────
// The camera streams MJPEG: a sequence of JPEG stills, one per binary
// WebSocket message. The OV2640 has no H.264 encoder, so JPEG is all it can
// produce. See documentation/video/esp32_cam_design.md for the full rationale.

// JPEG quality passed to the sensor: LOWER is better quality (and larger
// frames). 10 to 15 is the sweet spot for VGA on shared classroom WiFi. A
// sketch can override with RoboReach.cameraQuality(...) before beginCamera().
#ifndef ROBOREACH_CAM_QUALITY
#define ROBOREACH_CAM_QUALITY 12
#endif

// Target frames per second. The loop paces itself to this: 10 to 15 fps keeps
// latency low without saturating the uplink. Override with
// RoboReach.cameraFrameRate(...) before beginCamera().
#ifndef ROBOREACH_CAM_FPS
#define ROBOREACH_CAM_FPS 12
#endif

// Capture resolution is fixed at VGA (640x480) for now: the piloting sweet
// spot from the design doc, and one less thing for a beginner to get wrong.
// These feed the one-off cam_info message so the browser can size its canvas.
// (A future version can expose the frame size as a setter.)
#ifndef ROBOREACH_CAM_WIDTH
#define ROBOREACH_CAM_WIDTH 640
#endif
#ifndef ROBOREACH_CAM_HEIGHT
#define ROBOREACH_CAM_HEIGHT 480
#endif

// ── The library class ────────────────────────────────────────────────────────
// One global instance called RoboReach is created for you (like Serial).

class RoboReachClass {
public:
  RoboReachClass();

  // Connect to WiFi and to the default RoboReach relay, then register with
  // the ROV token from the settings page of the web app. Blocks until WiFi
  // is up, printing progress on Serial.
  void begin(const char *ssid, const char *password, const char *token);

  // Same, but against a specific relay host and port. Meant for development
  // with a relay running on the local network.
  void begin(const char *ssid, const char *password, const char *token,
             const char *host, uint16_t port);

  // ── Camera board (ESP32-CAM) ──────────────────────────────────────────────
  // Use these INSTEAD of begin() when the sketch runs on the ESP32-CAM. Same
  // WiFi credentials and the SAME ROV token as the motor board: the token is
  // what pairs the camera and the motor board to one ROV. Initialises the
  // camera, connects to the relay as the "rovCam" role, and from then on
  // update() captures and streams JPEG frames on its own.

  // Connect to WiFi and the default relay as the camera. Blocks until WiFi is
  // up, printing progress on Serial. Assumes an AI-Thinker style ESP32-CAM.
  void beginCamera(const char *ssid, const char *password, const char *token);

  // Same, but against a specific relay host and port (LAN development).
  void beginCamera(const char *ssid, const char *password, const char *token,
                   const char *host, uint16_t port);

  // Optional camera tuning. Call BEFORE beginCamera(); changing it later has
  // no effect. quality is the JPEG quality (10 to 30, lower is better),
  // fps is the target frame rate. Both have sensible defaults.
  void cameraQuality(int quality);
  void cameraFrameRate(int fps);

  // Call this once per loop(). On the motor board it pumps the WebSocket,
  // answers pings, enforces the failsafe, and sends heartbeats and automatic
  // telemetry. On the camera board it pumps the socket and streams JPEG
  // frames at the target frame rate. Without it nothing moves, no video
  // flows, and the relay soon marks the board offline.
  void update();

  // True when a new command has arrived since the last read(). The failsafe
  // also raises this with a "stop" so your stop handling always runs.
  bool available();

  // The latest command action as sent by the pilot's buttons: "forward",
  // "backward", "left", "right", "up", "down", "stop", or any custom string
  // a rebound button sends. Returns "" if no command has arrived yet.
  // Reading clears available() until the next command.
  String read();

  // Latest analog axis value, -1.0 to 1.0, for "x" (forward), "y" (strafe),
  // "z" (rise) or "yaw" (turn). 0 if that axis was never received, and 0
  // for anything else. Used by joystick and gamepad piloting.
  float axis(const char *name);

  // Latest calibration cap for one motor, 0.0 to 1.0. Motor ids are single
  // letters: "A", "B", "C", ... Defaults to 1.0 (full power). Multiply your
  // motor output by this so the pilot can balance uneven motors.
  float maxThrust(const char *motor);

  // Send one named numeric reading to the pilot page, for example
  // RoboReach.send("depth", 1.4). Shown as a live readout on the HUD.
  void send(const char *name, float value);
  void send(const String &name, float value) { send(name.c_str(), value); }

  // Send free text to the console area of the pilot page. Works like
  // Serial.println but visible in the browser, no USB cable needed.
  void log(const char *text);
  void log(const String &text) { log(text.c_str()); }

  // True while WiFi is up and the relay has accepted our registration.
  bool isConnected();

private:
  // Which board this instance is driving. Set by begin() vs beginCamera(),
  // it decides the register role and which update() path runs.
  enum Role { ROLE_ROV, ROLE_ROVCAM };

  void connectWiFi(const char *ssid, const char *password);
  void connectRelay(const char *host, uint16_t port);
  void handleEvent(WStype_t type, uint8_t *payload, size_t length);
  void handleMessage(uint8_t *payload);
  void sendJson(JsonDocument &doc);
  void triggerFailsafe();
  bool initCamera();           // camera mode only: bring up the OV2640
  void streamFrame();          // camera mode only: capture and send one frame

  // OTA (motor board, ESP32 only): defined only under #if defined(ESP32) in
  // the .cpp, like initCamera()/streamFrame() above. Every call site is
  // itself ESP32-guarded, so these are never linked on ESP8266.
  bool handleOtaStart(JsonDocument &doc);
  void handleOtaChunk(uint8_t *payload, size_t length);
  void finishOta(bool ok, const char *message);

  WebSocketsClient webSocket;

  Role role = ROLE_ROV;        // motor board unless beginCamera() was used
  String rovToken;
  bool begun = false;          // begin()/beginCamera() was called
  bool registered = false;     // relay accepted our registration
  bool fatalError = false;     // relay rejected us, do not keep retrying

  unsigned long lastInboundMs = 0;   // when ANY message last arrived
  unsigned long lastOutboundMs = 0;  // when we last sent anything
  unsigned long lastTelemetryMs = 0; // last automatic telemetry batch

  String currentAction = "";   // latest command action (edge-triggered)
  bool newCommand = false;     // set on arrival, cleared by read()

  float axes[4] = {0, 0, 0, 0};                 // x, y, z, yaw
  float motorLimits[ROBOREACH_MAX_MOTORS];      // caps for motors A..H
  bool driving = false;        // true while the pilot is asking for movement

  // ── OTA state (motor board, ESP32 only; unused on the camera board) ───────
  enum OtaState { OTA_IDLE, OTA_RECEIVING };
  OtaState otaState = OTA_IDLE;
  size_t otaExpectedSize = 0;   // total bytes announced by ota_start
  size_t otaWritten = 0;        // cumulative bytes written to flash so far
  unsigned long otaLastChunkMs = 0; // when the last chunk arrived (stall timeout)

  // ── Camera mode state (unused on the motor board) ──────────────────────────
  bool cameraReady = false;            // initCamera() succeeded
  bool camInfoSent = false;            // cam_info sent once after registering
  int camQuality = ROBOREACH_CAM_QUALITY;  // JPEG quality, see cameraQuality()
  int camFps = ROBOREACH_CAM_FPS;          // target fps, see cameraFrameRate()
  unsigned long lastFrameMs = 0;       // when the last frame went out (pacing)
};

// The single global instance every sketch uses.
extern RoboReachClass RoboReach;

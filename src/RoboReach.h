/*
 * RoboReach.h
 *
 * Arduino library that connects an ESP32 ROV to the RoboReach relay so
 * students can pilot it from the web app. It hides everything that is not
 * robotics: WiFi, the WebSocket, JSON parsing, registration, ping replies,
 * heartbeats and the safety failsafe all live in here.
 *
 * The student-facing API is deliberately Serial-like:
 *
 *   RoboReach.begin(ssid, password, token);
 *   RoboReach.update();                     // call every loop()
 *   if (RoboReach.available()) {
 *     String command = RoboReach.read();    // "forward", "stop", ...
 *   }
 *
 * Protocol reference: documentation/ws-communication/protocol.md in the
 * main RoboReach repository. This library implements the "rov" role.
 */

#pragma once

#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <WiFi.h>

// ── Tunable constants ────────────────────────────────────────────────────────
// All of these can be overridden by defining them in the sketch before
// including RoboReach.h. The defaults match the protocol spec.

// Default relay server. Students never type this: it is baked into the
// library so a sketch only needs WiFi credentials and the ROV token.
// PLACEHOLDER: update host and port when the public relay is deployed,
// before publishing the library. The begin() overload with host and port
// lets developers point at a LAN relay in the meantime.
#ifndef ROBOREACH_DEFAULT_HOST
#define ROBOREACH_DEFAULT_HOST "192.168.3.149"
#endif
#ifndef ROBOREACH_DEFAULT_PORT
#define ROBOREACH_DEFAULT_PORT 3001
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

  // Call this once per loop(). It pumps the WebSocket, answers pings,
  // enforces the failsafe, and sends heartbeats and automatic telemetry.
  // Without it nothing moves and the relay soon marks the ROV offline.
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
  void connectWiFi(const char *ssid, const char *password);
  void handleEvent(WStype_t type, uint8_t *payload, size_t length);
  void handleMessage(uint8_t *payload);
  void sendJson(JsonDocument &doc);
  void triggerFailsafe();

  WebSocketsClient webSocket;

  String rovToken;
  bool begun = false;          // begin() was called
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
};

// The single global instance every sketch uses.
extern RoboReachClass RoboReach;

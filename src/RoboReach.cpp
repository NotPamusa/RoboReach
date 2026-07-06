/*
 * RoboReach.cpp
 *
 * Implementation of the RoboReach library. Based on the reference firmware
 * ws_test5 from the main repository, reshaped into a class so student
 * sketches only see the Serial-like API declared in RoboReach.h.
 *
 * Protocol reference: documentation/ws-communication/protocol.md.
 */

#include "RoboReach.h"

// The single global instance, like Serial. Sketches use RoboReach.xxx().
RoboReachClass RoboReach;

RoboReachClass::RoboReachClass() {
  // Every motor starts uncapped until the pilot sends a motor_limit.
  for (int i = 0; i < ROBOREACH_MAX_MOTORS; i++) {
    motorLimits[i] = 1.0f;
  }
}

// ── Setup ─────────────────────────────────────────────────────────────────────

void RoboReachClass::begin(const char *ssid, const char *password,
                           const char *token) {
  begin(ssid, password, token, ROBOREACH_DEFAULT_HOST, ROBOREACH_DEFAULT_PORT);
}

void RoboReachClass::begin(const char *ssid, const char *password,
                           const char *token, const char *host,
                           uint16_t port) {
  rovToken = token;

  connectWiFi(ssid, password);

  Serial.printf("RoboReach: connecting to relay %s:%u\n", host, port);

  // Plain WebSocket for now. When the public relay is deployed behind TLS,
  // switch this to webSocket.beginSSL(host, port, "/") for wss.
  webSocket.begin(host, port, "/");
  webSocket.onEvent([this](WStype_t type, uint8_t *payload, size_t length) {
    handleEvent(type, payload, length);
  });
  webSocket.setReconnectInterval(ROBOREACH_RECONNECT_MS);

  lastInboundMs = millis();
  begun = true;
}

void RoboReachClass::connectWiFi(const char *ssid, const char *password) {
  // Disable WiFi modem power save. With it on (the ESP32 default) the radio
  // dozes between access point beacons and ping round trips jump between
  // ~10 ms and 100 to 300 ms. A piloted ROV wants a steady low latency
  // link, and the extra power draw is nothing next to the thrusters.
  WiFi.setSleep(false);

  WiFi.begin(ssid, password);
  Serial.print("RoboReach: connecting to WiFi");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println();
  Serial.print("RoboReach: WiFi connected, IP ");
  Serial.println(WiFi.localIP());
}

// ── The per-loop housekeeping ─────────────────────────────────────────────────

void RoboReachClass::update() {
  if (!begun) {
    return;
  }

  // A fatal registration error (wrong token, bad version) means retrying
  // will never help. Drop the connection and stop pumping the socket so
  // the auto-reconnect gives up too.
  if (fatalError) {
    if (webSocket.isConnected()) {
      webSocket.disconnect();
    }
    return;
  }

  webSocket.loop();

  unsigned long now = millis();

  // Failsafe deadman (spec section 5.1). The browser pings every ~250 ms,
  // so total silence for this long while driving means the pilot is gone.
  if (driving && now - lastInboundMs > ROBOREACH_FAILSAFE_MS) {
    triggerFailsafe();
  }

  if (registered) {
    // Automatic telemetry: WiFi signal and uptime, so the pilot page shows
    // live readings even from the most minimal student sketch. Sketches
    // add their own readings with RoboReach.send(name, value).
    if (now - lastTelemetryMs > ROBOREACH_TELEMETRY_MS) {
      lastTelemetryMs = now;
      send("rssi", WiFi.RSSI());
      send("uptime", now / 1000);
    }

    // Quiet heartbeat: every send refreshes lastOutboundMs, so this only
    // fires when telemetry and pongs have genuinely gone silent. It keeps
    // the relay from marking a quiet ROV as offline (spec section 4.6).
    if (now - lastOutboundMs > ROBOREACH_HEARTBEAT_MS) {
      JsonDocument doc;
      doc["type"] = "heartbeat";
      sendJson(doc);
    }
  }
}

// When the pilot goes silent the library acts exactly as if a "stop"
// command had arrived: read() will hand the sketch a "stop", and all axes
// read 0. The sketch only has to handle "stop" correctly, which it must do
// anyway (spec section 5.1).
void RoboReachClass::triggerFailsafe() {
  Serial.println("RoboReach: FAILSAFE, no messages from the pilot, stopping.");
  currentAction = "stop";
  axes[0] = axes[1] = axes[2] = axes[3] = 0;
  driving = false;
  newCommand = true;
}

// ── Student-facing reads ──────────────────────────────────────────────────────

bool RoboReachClass::available() {
  return newCommand;
}

String RoboReachClass::read() {
  newCommand = false;
  return currentAction;
}

float RoboReachClass::axis(const char *name) {
  if (name == nullptr) return 0;
  if (strcmp(name, "x") == 0) return axes[0];
  if (strcmp(name, "y") == 0) return axes[1];
  if (strcmp(name, "z") == 0) return axes[2];
  if (strcmp(name, "yaw") == 0) return axes[3];
  return 0;
}

float RoboReachClass::maxThrust(const char *motor) {
  // Motor ids are single letters, "A" through "H". Lowercase is accepted
  // so a typo in a sketch does not silently return the wrong cap.
  if (motor == nullptr || motor[0] == '\0' || motor[1] != '\0') return 1.0f;
  int index = toupper(motor[0]) - 'A';
  if (index < 0 || index >= ROBOREACH_MAX_MOTORS) return 1.0f;
  return motorLimits[index];
}

bool RoboReachClass::isConnected() {
  return WiFi.status() == WL_CONNECTED && registered;
}

// ── Student-facing sends ──────────────────────────────────────────────────────

void RoboReachClass::send(const char *name, float value) {
  // The relay only accepts messages after registration, so anything sent
  // earlier would be dropped anyway.
  if (!registered) return;
  JsonDocument doc;
  doc["type"] = "telemetry";
  doc["name"] = name;
  doc["value"] = value;
  sendJson(doc);
}

void RoboReachClass::log(const char *text) {
  if (!registered) return;
  JsonDocument doc;
  doc["type"] = "log";
  doc["text"] = text;
  sendJson(doc);
}

// Serialize and send one JSON message, tracking the outbound timestamp so
// the quiet heartbeat knows when it is actually needed.
void RoboReachClass::sendJson(JsonDocument &doc) {
  String out;
  serializeJson(doc, out);
  webSocket.sendTXT(out);
  lastOutboundMs = millis();
}

// ── WebSocket events and message parsing ──────────────────────────────────────

void RoboReachClass::handleEvent(WStype_t type, uint8_t *payload,
                                 size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      Serial.println("RoboReach: connected to relay, registering...");
      JsonDocument doc;
      doc["type"] = "register";
      doc["role"] = "rov";
      doc["token"] = rovToken;
      doc["v"] = ROBOREACH_PROTOCOL_VERSION;
      sendJson(doc);
      break;
    }

    case WStype_DISCONNECTED:
      // Only announce a drop we did not expect. This event also fires on
      // every failed reconnect attempt, which would flood the monitor.
      if (registered) {
        Serial.println("RoboReach: disconnected from relay, retrying...");
      }
      registered = false;
      break;

    case WStype_ERROR:
      Serial.printf("RoboReach: socket error: %s\n", (char *)payload);
      break;

    case WStype_TEXT:
      handleMessage(payload);
      break;

    default:
      // Binary frames and fragments are not part of the protocol.
      break;
  }
}

void RoboReachClass::handleMessage(uint8_t *payload) {
  // Any inbound message proves the pilot side is alive, which is what the
  // failsafe deadline watches (spec section 5.1).
  lastInboundMs = millis();

  JsonDocument doc;
  DeserializationError error = deserializeJson(doc, payload);
  if (error) {
    return; // malformed JSON is dropped silently, like everywhere else
  }

  const char *rawType = doc["type"];
  if (!rawType) return;
  String msgType = rawType;

  if (msgType == "ping") {
    // Echo straight back with the same id. The browser matches ids to
    // measure the full round trip. Runs ~4 times per second, keep it lean.
    JsonDocument pong;
    pong["type"] = "pong";
    pong["id"] = doc["id"];
    sendJson(pong);

  } else if (msgType == "command") {
    // Edge-triggered: one message on press, one "stop" on release. The
    // action string is open, the sketch owns its meaning.
    const char *action = doc["action"];
    if (action) {
      currentAction = action;
      newCommand = true;
      driving = currentAction != "stop";
    }

  } else if (msgType == "axes") {
    // Missing axes mean 0 (neutral), which the | 0.0f default handles.
    axes[0] = doc["x"] | 0.0f;
    axes[1] = doc["y"] | 0.0f;
    axes[2] = doc["z"] | 0.0f;
    axes[3] = doc["yaw"] | 0.0f;
    driving = axes[0] != 0 || axes[1] != 0 || axes[2] != 0 || axes[3] != 0;

  } else if (msgType == "motor_limit") {
    // One motor per message: {"motor": "A", "limit": 0.8}
    const char *motor = doc["motor"];
    float limit = doc["limit"] | 1.0f;
    limit = constrain(limit, 0.0f, 1.0f);
    if (motor && motor[0] != '\0' && motor[1] == '\0') {
      int index = toupper(motor[0]) - 'A';
      if (index >= 0 && index < ROBOREACH_MAX_MOTORS) {
        motorLimits[index] = limit;
      }
    }

  } else if (msgType == "registered") {
    registered = true;
    Serial.println("RoboReach: relay accepted registration.");
    log("firmware online");

  } else if (msgType == "error") {
    const char *code = doc["code"];
    const char *message = doc["message"];
    Serial.printf("RoboReach: relay error [%s]: %s\n",
                  code ? code : "?", message ? message : "");

    // invalid_token means the token in the sketch does not match any ROV,
    // and bad_version means this library is too new for the relay. Neither
    // can be fixed by retrying, so stop trying (update() sees the flag).
    String errorCode = code ? code : "";
    if (errorCode == "invalid_token" || errorCode == "bad_version" ||
        errorCode == "invalid_role") {
      fatalError = true;
      if (errorCode == "invalid_token") {
        Serial.println(
            "RoboReach: check ROV_TOKEN in your sketch against the token "
            "shown on the ROV settings page of the website.");
      }
    }
  }
  // Unknown types are ignored on purpose (spec section 1), so old firmware
  // keeps working when new message types are added.
}

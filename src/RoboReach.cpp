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

// The camera driver only exists on the ESP32, so everything camera related
// is compiled only there. On other chips (ESP8266) beginCamera() still
// compiles, but reports a clear error at runtime instead of streaming.
#if defined(ESP32)

// esp_camera ships with the ESP32 Arduino core, so it needs no entry in
// library.properties. It is only ever used after beginCamera(); a motor-board
// sketch pulls in the header but none of its code runs, costing only flash.
#include "esp_camera.h"

// AI-Thinker ESP32-CAM pin map. This is the board almost every classroom uses,
// so it is baked in rather than made a setter. The values are the well known
// AI-Thinker pinout (matching the esp32 core's camera_pins.h for this model).
#define ROBOREACH_CAM_PWDN     32
#define ROBOREACH_CAM_RESET    -1
#define ROBOREACH_CAM_XCLK      0
#define ROBOREACH_CAM_SIOD     26
#define ROBOREACH_CAM_SIOC     27
#define ROBOREACH_CAM_Y9       35
#define ROBOREACH_CAM_Y8       34
#define ROBOREACH_CAM_Y7       39
#define ROBOREACH_CAM_Y6       36
#define ROBOREACH_CAM_Y5       21
#define ROBOREACH_CAM_Y4       19
#define ROBOREACH_CAM_Y3       18
#define ROBOREACH_CAM_Y2        5
#define ROBOREACH_CAM_VSYNC    25
#define ROBOREACH_CAM_HREF     23
#define ROBOREACH_CAM_PCLK     22

#endif // defined(ESP32)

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
  role = ROLE_ROV;
  rovToken = token;

  connectWiFi(ssid, password);
  connectRelay(host, port);
}

// ── Camera setup (ESP32-CAM board) ──────────────────────────────────────────

void RoboReachClass::cameraQuality(int quality) {
  // Only meaningful before beginCamera(): the sensor is configured once, in
  // initCamera(). Clamp to the range esp_camera accepts.
  camQuality = constrain(quality, 10, 63);
}

void RoboReachClass::cameraFrameRate(int fps) {
  // At least 1 fps so the pacing maths never divides by zero.
  camFps = fps < 1 ? 1 : fps;
}

void RoboReachClass::beginCamera(const char *ssid, const char *password,
                                 const char *token) {
  beginCamera(ssid, password, token, ROBOREACH_DEFAULT_HOST,
              ROBOREACH_DEFAULT_PORT);
}

void RoboReachClass::beginCamera(const char *ssid, const char *password,
                                 const char *token, const char *host,
                                 uint16_t port) {
#if defined(ESP32)
  role = ROLE_ROVCAM;
  rovToken = token;

  // Bring the camera up first: no point joining the relay if the sensor is
  // not there. A failure here is fatal (a wiring or PSRAM problem that
  // retrying cannot fix), so update() will not keep hammering the relay.
  if (!initCamera()) {
    Serial.println(
        "RoboReach: camera init FAILED. Check that this is an ESP32-CAM with "
        "working PSRAM and the OV2640 ribbon seated. Video will not stream.");
    fatalError = true;
    begun = true;
    return;
  }

  connectWiFi(ssid, password);
  connectRelay(host, port);
#else
  // No camera driver exists for this chip, so fail with a clear message
  // instead of a cryptic compile error in the student's sketch. Same fatal
  // path as a broken camera on a real ESP32-CAM: update() goes quiet.
  (void)ssid;
  (void)password;
  (void)token;
  (void)host;
  (void)port;
  Serial.println(
      "RoboReach: beginCamera() needs an ESP32-CAM board. This chip has no "
      "camera support; use begin() for the motor board instead. Video will "
      "not stream.");
  fatalError = true;
  begun = true;
#endif
}

// Shared relay wiring for both begin() and beginCamera(). Kept in one place so
// the connection setup can never drift between the two boards.
void RoboReachClass::connectRelay(const char *host, uint16_t port) {
  Serial.printf("RoboReach: connecting to relay %s:%u\n", host, port);

  // Port 443 means the production relay behind nginx: TLS (wss://), and the
  // relay only answers on the /ws path (nginx routes everything else to the
  // Next.js app). Any other port is assumed to be a LAN relay reached
  // directly, so plain ws:// at the root path.
  if (port == 443) {
    webSocket.beginSSL(host, port, "/ws");
  } else {
    webSocket.begin(host, port, "/");
  }

  webSocket.onEvent([this](WStype_t type, uint8_t *payload, size_t length) {
    handleEvent(type, payload, length);
  });
  webSocket.setReconnectInterval(ROBOREACH_RECONNECT_MS);

  lastInboundMs = millis();
  begun = true;
}

// Bring up the OV2640 in JPEG mode at VGA. Two frame buffers in PSRAM plus
// grab-latest keep piloting latency low: the loop always sends the freshest
// frame instead of draining a backlog. Returns false if the sensor is absent
// or PSRAM is missing (the ESP32-CAM needs PSRAM for VGA JPEG buffers).
// Only compiled on the ESP32: other chips never reach a camera code path.
#if defined(ESP32)
bool RoboReachClass::initCamera() {
  camera_config_t config = {};
  config.ledc_channel = LEDC_CHANNEL_0;
  config.ledc_timer = LEDC_TIMER_0;
  config.pin_d0 = ROBOREACH_CAM_Y2;
  config.pin_d1 = ROBOREACH_CAM_Y3;
  config.pin_d2 = ROBOREACH_CAM_Y4;
  config.pin_d3 = ROBOREACH_CAM_Y5;
  config.pin_d4 = ROBOREACH_CAM_Y6;
  config.pin_d5 = ROBOREACH_CAM_Y7;
  config.pin_d6 = ROBOREACH_CAM_Y8;
  config.pin_d7 = ROBOREACH_CAM_Y9;
  config.pin_xclk = ROBOREACH_CAM_XCLK;
  config.pin_pclk = ROBOREACH_CAM_PCLK;
  config.pin_vsync = ROBOREACH_CAM_VSYNC;
  config.pin_href = ROBOREACH_CAM_HREF;
  config.pin_sccb_sda = ROBOREACH_CAM_SIOD;
  config.pin_sccb_scl = ROBOREACH_CAM_SIOC;
  config.pin_pwdn = ROBOREACH_CAM_PWDN;
  config.pin_reset = ROBOREACH_CAM_RESET;
  config.xclk_freq_hz = 20000000;       // 20 MHz sensor clock, the usual value
  config.pixel_format = PIXFORMAT_JPEG; // the only format we stream
  config.frame_size = FRAMESIZE_VGA;    // 640x480, the piloting sweet spot
  config.jpeg_quality = camQuality;     // lower is better quality
  config.fb_count = 2;                  // double buffer for a steady frame rate
  config.fb_location = CAMERA_FB_IN_PSRAM;
  config.grab_mode = CAMERA_GRAB_LATEST; // always hand us the newest frame

  esp_err_t err = esp_camera_init(&config);
  if (err != ESP_OK) {
    Serial.printf("RoboReach: esp_camera_init failed (0x%x)\n", err);
    return false;
  }

  cameraReady = true;
  Serial.println("RoboReach: camera ready (VGA JPEG).");
  return true;
}
#endif // defined(ESP32)

void RoboReachClass::connectWiFi(const char *ssid, const char *password) {
  // Disable WiFi modem power save. With it on (the default) the radio dozes
  // between access point beacons and ping round trips jump between ~10 ms
  // and 100 to 300 ms. A piloted ROV wants a steady low latency link, and
  // the extra power draw is nothing next to the thrusters. The ESP8266 core
  // spells the call differently (its setSleep alias only exists on newer
  // core versions, so the classic setSleepMode is the safe portable choice).
#if defined(ESP8266)
  WiFi.setSleepMode(WIFI_NONE_SLEEP);
#else
  WiFi.setSleep(false);
#endif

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

  // The camera board has its own, much simpler per-loop job: no controls to
  // parse, no failsafe (it receives no drive commands), just push frames.
  // Camera role only exists on the ESP32, so other chips skip this branch
  // entirely (on them beginCamera() already stopped at the fatalError above).
#if defined(ESP32)
  if (role == ROLE_ROVCAM) {
    if (registered) {
      // Pace to the target frame rate. sendTXT/sendBIN inside streamFrame()
      // refresh lastOutboundMs, so the quiet heartbeat below only fires if
      // capture stalls and no frames are going out.
      if (cameraReady && now - lastFrameMs >= (unsigned long)(1000 / camFps)) {
        streamFrame();
      }

      // Same quiet heartbeat as the motor board: keeps a stalled camera from
      // being swept offline while it recovers (spec section 4.6).
      if (now - lastOutboundMs > ROBOREACH_HEARTBEAT_MS) {
        JsonDocument doc;
        doc["type"] = "heartbeat";
        sendJson(doc);
      }
    }
    return;
  }

  // A killed or hung uploader (ota-push.ts crashed, network dropped) would
  // otherwise leave the board stuck in OTA_RECEIVING forever, ignoring all
  // drive input. Abort back to normal piloting once the next chunk is overdue.
  if (otaState == OTA_RECEIVING && now - otaLastChunkMs > ROBOREACH_OTA_CHUNK_TIMEOUT_MS) {
    Serial.println("RoboReach: OTA stalled, no chunk arrived in time. Aborting.");
    finishOta(false, "timeout waiting for next chunk");
  }
#endif // defined(ESP32)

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

// Capture one JPEG frame and send it as a single BINARY WebSocket message.
// Binary versus text is what tells the relay and browser a frame from the
// JSON control protocol, so no framing header is needed: JPEG is self
// delimiting and there is exactly one camera per room.
// Only compiled on the ESP32, like initCamera() above.
#if defined(ESP32)
void RoboReachClass::streamFrame() {
  // Never queue frames into a socket that is not ready: the WebSockets library
  // would buffer them in RAM and the ESP32-CAM has little to spare.
  if (!webSocket.isConnected() || !registered) return;

  camera_fb_t *fb = esp_camera_fb_get();
  if (!fb) {
    // A dropped grab is normal under load; just skip this slot and try again.
    Serial.println("RoboReach: camera frame grab failed, skipping.");
    return;
  }

  webSocket.sendBIN(fb->buf, fb->len);
  esp_camera_fb_return(fb); // hand the buffer back so it can be reused

  unsigned long now = millis();
  lastOutboundMs = now;
  lastFrameMs = now;
}
#endif // defined(ESP32)

// ── OTA firmware update (motor board, ESP32 only) ─────────────────────────────
// See documentation/ws-communication/ota_design.md for the full design. The
// firmware image travels as raw binary WS frames (handleOtaChunk, called
// from handleEvent's WStype_BIN case), one chunk at a time: the uploader
// waits for this board's ota_ack before sending the next, so Update.write()
// is always handed one small chunk and returns immediately. That is what
// keeps update()'s loop (and therefore webSocket.loop(), the failsafe and
// the heartbeat) running throughout the whole transfer.
#if defined(ESP32)
bool RoboReachClass::handleOtaStart(JsonDocument &doc) {
  JsonDocument ack;
  ack["type"] = "ota_ack";

  // Reject, don't queue: a pilot mid-session must never be interrupted by a
  // flash write competing for CPU and timing budget. The uploader is
  // expected to retry later, once the ROV is idle.
  if (driving) {
    ack["ok"] = false;
    ack["written"] = 0;
    ack["reason"] = "busy";
    sendJson(ack);
    return false;
  }
  if (otaState != OTA_IDLE) {
    ack["ok"] = false;
    ack["written"] = 0;
    ack["reason"] = "already_in_progress";
    sendJson(ack);
    return false;
  }

  size_t size = doc["size"] | 0;
  const char *md5 = doc["md5"];

  if (size == 0 || !Update.begin(size)) {
    ack["ok"] = false;
    ack["written"] = 0;
    ack["reason"] = "no_space";
    sendJson(ack);
    return false;
  }
  if (md5 && strlen(md5) == 32) {
    Update.setMD5(md5);
  }

  otaState = OTA_RECEIVING;
  otaExpectedSize = size;
  otaWritten = 0;
  otaLastChunkMs = millis();
  log("OTA started");

  ack["ok"] = true;
  ack["written"] = 0;
  sendJson(ack);
  return true;
}

void RoboReachClass::handleOtaChunk(uint8_t *payload, size_t length) {
  // A chunk that arrives with no session running (before ota_start, or after
  // this transfer already finished/aborted) is stale; drop it quietly.
  if (otaState != OTA_RECEIVING) return;

  JsonDocument ack;
  ack["type"] = "ota_ack";

  if (length > ROBOREACH_OTA_MAX_CHUNK) {
    ack["ok"] = false;
    ack["written"] = otaWritten;
    ack["reason"] = "chunk_too_large";
    sendJson(ack);
    finishOta(false, "chunk exceeded max size");
    return;
  }

  otaLastChunkMs = millis();
  size_t written = Update.write(payload, length);
  otaWritten += written;

  if (written != length || Update.hasError()) {
    ack["ok"] = false;
    ack["written"] = otaWritten;
    ack["reason"] = "write_error";
    sendJson(ack);
    finishOta(false, "flash write failed");
    return;
  }

  ack["ok"] = true;
  ack["written"] = otaWritten;
  sendJson(ack);

  if (otaWritten >= otaExpectedSize) {
    bool ok = Update.end() && !Update.hasError();
    finishOta(ok, ok ? "flashed, rebooting" : "update verification failed");
  }
}

// Ends the current OTA session, reporting the result and (on success)
// rebooting into the freshly written image. Every path that clears otaState
// has already resolved the Update.h transaction one way or the other
// (Update.end() above, or Update.abort() here), so a fresh ota_start is
// always safe to accept immediately after.
void RoboReachClass::finishOta(bool ok, const char *message) {
  JsonDocument doc;
  doc["type"] = "ota_complete";
  doc["ok"] = ok;
  doc["message"] = message;
  sendJson(doc);
  log(message);

  otaState = OTA_IDLE;
  otaWritten = 0;
  otaExpectedSize = 0;

  if (ok) {
    webSocket.loop(); // flush ota_complete before the socket goes away
    delay(250);
    ESP.restart();
  } else {
    Update.abort();
  }
}
#endif // defined(ESP32)

// ── WebSocket events and message parsing ──────────────────────────────────────

void RoboReachClass::handleEvent(WStype_t type, uint8_t *payload,
                                 size_t length) {
  switch (type) {
    case WStype_CONNECTED: {
      Serial.println("RoboReach: connected to relay, registering...");
      JsonDocument doc;
      doc["type"] = "register";
      // The role tells the relay which board this is: "rov" pilots the motors,
      // "rovCam" streams video. Both pair to the ROV by the same token.
      doc["role"] = (role == ROLE_ROVCAM) ? "rovCam" : "rov";
      doc["token"] = rovToken;
      doc["v"] = ROBOREACH_PROTOCOL_VERSION;
      sendJson(doc);
      // A reconnect must re-announce the stream, so let cam_info be sent again.
      camInfoSent = false;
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

    case WStype_BIN:
      // The only binary payload the motor board ever receives is a firmware
      // chunk during an OTA session (announced by ota_start); the camera
      // board never receives binary at all, it only sends frames.
#if defined(ESP32)
      if (role == ROLE_ROV) handleOtaChunk(payload, length);
#endif
      break;

    default:
      // Fragmented frames are not part of the protocol.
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
    // Drive input is ignored while flashing: the pilot has already been told
    // "busy" at ota_start time, and an in-flight command must not resurrect
    // driving mid-write (see the ota_start busy check below).
    if (otaState != OTA_IDLE) return;
    // Edge-triggered: one message on press, one "stop" on release. The
    // action string is open, the sketch owns its meaning.
    const char *action = doc["action"];
    if (action) {
      currentAction = action;
      newCommand = true;
      driving = currentAction != "stop";
    }

  } else if (msgType == "axes") {
    if (otaState != OTA_IDLE) return;
    // Missing axes mean 0 (neutral), which the | 0.0f default handles.
    axes[0] = doc["x"] | 0.0f;
    axes[1] = doc["y"] | 0.0f;
    axes[2] = doc["z"] | 0.0f;
    axes[3] = doc["yaw"] | 0.0f;
    driving = axes[0] != 0 || axes[1] != 0 || axes[2] != 0 || axes[3] != 0;

  } else if (msgType == "ota_start") {
#if defined(ESP32)
    if (role == ROLE_ROV) {
      handleOtaStart(doc);
    } else {
      // A stray ota_start reached a camera-board instance; the relay design
      // never routes it there, but reply plainly if it somehow does.
      JsonDocument ack;
      ack["type"] = "ota_ack";
      ack["ok"] = false;
      ack["written"] = 0;
      ack["reason"] = "unsupported";
      sendJson(ack);
    }
#else
    // OTA is ESP32-only (see ota_design.md); tell the uploader plainly
    // instead of silently hanging it.
    JsonDocument ack;
    ack["type"] = "ota_ack";
    ack["ok"] = false;
    ack["written"] = 0;
    ack["reason"] = "unsupported";
    sendJson(ack);
#endif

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

    if (role == ROLE_ROVCAM) {
      // Tell the browser the frame dimensions once, so it can size its canvas
      // before the first JPEG arrives. Frames themselves are binary; this is
      // the only JSON the camera sends besides heartbeats.
      if (!camInfoSent) {
        JsonDocument doc;
        doc["type"] = "cam_info";
        doc["width"] = ROBOREACH_CAM_WIDTH;
        doc["height"] = ROBOREACH_CAM_HEIGHT;
        sendJson(doc);
        camInfoSent = true;
      }
      lastFrameMs = millis(); // start the frame pacing clock fresh
    } else {
      log("firmware online");
    }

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

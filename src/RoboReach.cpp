#include "RoboReach.h"

RoboReachClass RoboReach; // the singleton

void RoboReachClass::begin(const char* ssid, const char* pass, const char* token, const char* host, const uint16_t port) {
  _token = String(token);
  _host = String(host);
  _port = port;

  // --- WiFi ---
  Serial.print("[RoboReach] Connecting to WiFi");
  WiFi.begin(ssid, pass);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500); Serial.print(".");
  }
  Serial.println(" connected!");

  _connectWebSocket();
}

void RoboReachClass::_connectWebSocket() {
  _ws.begin(_host.c_str(), _port, "/");
  _ws.onEvent([this](WStype_t t, uint8_t* p, size_t l) {
    this->_onEvent(t, p, l);
  });
  Serial.println("[RoboReach] Connecting to relay...");
}

void RoboReachClass::update() {
  _ws.loop(); // must run every loop

  // auto heartbeat every 5 seconds
  if (millis() - _lastHeartbeat > 5000) {
    _ws.sendTXT("{\"type\":\"heartbeat\"}");
    _lastHeartbeat = millis();
  }
}

void RoboReachClass::_onEvent(WStype_t type, uint8_t* payload, size_t length) {
  if (type == WStype_CONNECTED) {
    // send registration immediately on connect/reconnect
    String msg = "{\"type\":\"register\",\"role\":\"rov\",\"token\":\"" + _token + "\"}";
    _ws.sendTXT(msg);
    Serial.println("[RoboReach] Registered with relay!");
  }
  else if (type == WStype_TEXT) {
    JsonDocument doc;
    deserializeJson(doc, payload, length);
    if (doc["type"] == "command") {
      _enqueue(doc["instruction"].as<String>());
    }
  }
  else if (type == WStype_DISCONNECTED) {
    Serial.println("[RoboReach] Disconnected — will retry...");
    // WebSocketsClient handles reconnect automatically
  }
}
#pragma once
#include <WebSocketsClient.h>
#include <ArduinoJson.h>
#include <WiFi.h>

class RoboReachClass {
public:
  void   begin(const char* ssid, const char* password, const char* token, const char* host = "roboreach.udg.edu", uint16_t port = 3001);
  void   update();           // call every loop()
  bool   available();        // is a command waiting?
  String read();             // get next command
  // void   send(String key, float value); // optional: send telemetry back

private:
  WebSocketsClient _ws;
  String           _token;
  String           _host;
  uint16_t         _port;
  String           _cmdQueue[16];  // simple ring buffer
  int              _qHead = 0, _qTail = 0;
  unsigned long    _lastHeartbeat = 0;

  void _onEvent(WStype_t type, uint8_t* payload, size_t length);
  void _connectWebSocket();
  void _enqueue(String cmd);
};

extern RoboReachClass RoboReach; // singleton, just like Serial
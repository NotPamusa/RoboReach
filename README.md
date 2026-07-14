# RoboReach

Arduino library that connects an ESP32 or ESP8266 controlled ROV to the RoboReach platform, so you can pilot it live from the web app.

The library handles everything that is not pure motor control and logic: WiFi, HTTPS, upgrading protocol to Websockets, maintaining connection to the RoboReach relay (pinging), telemetry, parsing messages, safety systems (stop if connection to the relay is lost). 
It abstracts all of it into a collection of Serial-like functions (.begin(), .read(), etc), to help students and users learn the basics of coding in Arduino, while making it more accessible and easy to pilot their creation through the web.

```cpp
#include <RoboReach.h>

void setup() {
  Serial.begin(115200);
  RoboReach.begin("MyWiFi", "MyPassword", "my-rov-token");
}

void loop() {
  RoboReach.update();

  if (RoboReach.available()) {
    String command = RoboReach.read();
    if (command == "forward") { /* motors ahead */ }
    if (command == "stop")    { /* all motors off */ }
  }
}
```

## Supported boards

- **Motor board**: any ESP32 or ESP8266 board (NodeMCU, Wemos D1 Mini, DevKit, ...).
- **Camera board**: the AI-Thinker ESP32-CAM only. The camera needs the ESP32 camera driver and PSRAM, which the ESP8266 does not have, so `beginCamera()` on any other board prints an error instead of streaming.

Both chips only support 2.4 GHz WiFi networks.

## Installation

1. In the Arduino IDE, open **Tools > Manage Libraries**.
2. Search for **RoboReach** and click Install. Accept when asked to also install its dependencies (**WebSockets** by Markus Sattler and **ArduinoJson** by Benoit Blanchon).
3. Select your board under **Tools > Board** (install the "esp32" boards package by Espressif, or the "esp8266" package by ESP8266 Community, if you have not already).

If the RoboReach library does not appear in the Library Manager, you can install it manually from GitHub:
1. Go to the [RoboReach GitHub repository](https://github.com/NotPamusa/RoboReach).
2. Click the green **Code** button and select **Download ZIP**.
3. In the Arduino IDE, open **Sketch > Include Library > Add .ZIP Library...** and select the downloaded ZIP file.

## Quick start

1. Create your ROV on the RoboReach website and open its **settings page**. Copy the ROV token shown there.
2. In the Arduino IDE open **File > Examples > RoboReach > BasicControl**.
3. Fill in your WiFi name, WiFi password, and the token.
4. Upload to your ESP32 or ESP8266 and open the Serial Monitor at 115200 baud.
5. Open your ROV's pilot page on the website. The sub indicator turns green, and every button you press prints on the Serial Monitor. Now replace those comments with your motor code.

## Connecting to a relay

By default, the library connects to the public RoboReach relay at `roboreach.udg.edu`, so most sketches never need to think about this at all. If you are developing against a relay running on your own network instead, use the 5-argument overload, `begin(ssid, pass, token, host, port)` (or `beginCamera(...)`), to point at that relay's address and port instead of the public one.

## API

| Call | What it does |
|---|---|
| `RoboReach.begin(ssid, pass, token)` | Connects WiFi and registers with the RoboReach relay. Call once in `setup()`. Accepts optional `host` and `port` parameters to point at a development relay instead of the public one: `begin(ssid, pass, token, host, port)`. On an ESP32-CAM board, use `beginCamera()` instead, with the exact same parameters. |
| `RoboReach.update()` | Keeps everything alive. Call every `loop()`, always. |
| `RoboReach.available()` | `true` when a new command has arrived since the last `read()`. |
| `RoboReach.read()` | The latest command as a `String`: `"forward"`, `"backward"`, `"left"`, `"right"`, `"up"`, `"down"`, `"stop"`, or any custom action a rebound button sends. |
| `RoboReach.axis("x")` | Latest joystick value, `-1.0` to `1.0`, for `"x"` (forward), `"y"` (strafe), `"z"` (rise) or `"yaw"` (turn). `0` when no joystick is in use. |
| `RoboReach.maxThrust("A")` | Calibration cap for one motor, `0.0` to `1.0` (default `1.0`), set by the pilot on the website. Multiply your motor output by it. |
| `RoboReach.send("depth", 1.4)` | Sends one named reading, shown live on the pilot page. |
| `RoboReach.log("motors armed")` | Sends free text to the console on the pilot page. Like `Serial.println`, but visible in the browser with no USB cable. |
| `RoboReach.isConnected()` | `true` while WiFi is up and the server has accepted the ROV. |

Commands are edge triggered: a held button sends its action once, and releasing it sends `"stop"` once. Your sketch keeps doing whatever the last command asked until the next one arrives.

See **File > Examples > RoboReach > AdvancedControl** for joystick axes, motor calibration, and custom telemetry on a three motor ROV.

## Camera board (ESP32-CAM)

The ROV can optionally carry a second board, an AI-Thinker ESP32-CAM, that streams first-person video to the pilot page next to the pool cameras. It runs the same library, so its whole sketch is:

```cpp
#include <RoboReach.h>

void setup() {
  Serial.begin(115200);
  // Same WiFi and the SAME token as the motor board:
  RoboReach.beginCamera("MyWiFi", "MyPassword", "my-rov-token");  
  // Only difference between ESP32 and ESP32-CAM: ".begin() -> .beginCamera()" 
}

void loop() {
  RoboReach.update(); // captures and streams JPEG frames for you
}
```

Flash this to the ESP32-CAM board (select **AI Thinker ESP32-CAM** under **Tools > Board**) and your motor sketch to the main ESP32. The shared token is what pairs the video and the controls to one ROV, so the camera needs no controls of its own. See **File > Examples > RoboReach > CameraStream**.

| Call | What it does |
|---|---|
| `RoboReach.beginCamera(ssid, pass, token)` | Brings up the camera, connects to the server as the video source, and starts streaming. Use instead of `begin()` on the camera board. |
| `RoboReach.cameraQuality(12)` | Optional, before `beginCamera()`. JPEG quality (10 to 30, lower is sharper and heavier). Default 12. |
| `RoboReach.cameraFrameRate(15)` | Optional, before `beginCamera()`. Target frames per second. Default 12. |

Video is sent as MJPEG (a stream of JPEG frames) at VGA (640x480), which is the low latency sweet spot for the ESP32-CAM. The `beginCamera(ssid, pass, token, host, port)` form points at a development relay, just like `begin()`.

## What the library does for you automatically

- **Registration and reconnection.** Joins WiFi, registers with the server using your token, and reconnects by itself if the link drops.
- **Ping replies.** The pilot page measures the real round trip latency to your ROV. The library answers those pings so the latency badge works.
- **Safety failsafe.** If nothing has been heard from the pilot for 1 second while the ROV is being driven, the library delivers a `"stop"` command to your sketch, exactly as if the pilot had pressed STOP. Handle `"stop"` correctly and your ROV can never run away.
- **Liveness heartbeat.** Keeps the server from marking a quiet ROV as offline.
- **Basic telemetry.** Reports WiFi signal strength and uptime to the pilot page every couple of seconds, with zero code in your sketch.

## Troubleshooting

- **`RELAY ERROR [invalid_token]` on the Serial Monitor.** The token in your sketch does not match any ROV. Copy it again from the ROV settings page on the website. Tokens change when someone presses the rotate button there.
- **Stuck on `connecting to WiFi.....`** Wrong WiFi name or password, or the network is 5 GHz only (both the ESP32 and the ESP8266 need a 2.4 GHz network. If using your phone hotspot, enable "Maximize Compatibility").
- **Connected but the pilot page shows the sub offline.** Make sure `RoboReach.update()` is called in every pass of `loop()`, with no `delay()` calls long enough to starve it.
- **Motors keep running when the browser closes.** Your `"stop"` handling must stop every motor. The library guarantees the `"stop"` is delivered; stopping the hardware is your sketch's job.

## License

See [LICENSE](LICENSE).

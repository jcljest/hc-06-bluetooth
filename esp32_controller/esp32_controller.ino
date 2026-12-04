// ESP32 controller for an HC-06 robot/receiver.
//
//   iPhone (Safari) --Wi-Fi--> ESP32 --Bluetooth Classic--> HC-06 --> Arduino
//   physical buttons ---------^
//
// Needs the original ESP32 (WROOM/WROVER). S2/S3/C3 have no Bluetooth Classic.
// Arduino IDE: Tools > Partition Scheme > "Huge APP".

#include <WiFi.h>
#include <WebServer.h>
#include "BluetoothSerial.h"

const char* AP_SSID     = "RobotCtrl";
const char* AP_PASS     = "robot1234";   // must be 8+ characters
const char* TARGET_NAME = "HC-06";       // or the name set by teacher/hc-06/name_sensor.py

// false = bench test with no HC-06: commands and raw joystick values only print
// to the serial monitor, and the ESP32 never tries to connect. Set true to use the HC-06.
const bool USE_BT = false;

BluetoothSerial SerialBT;
WebServer server(80);

struct Btn { uint8_t pin; char cmd; bool last; };
Btn btns[] = { {13, 'F', false}, {14, 'B', false}, {27, 'L', false}, {26, 'R', false} };
const int N = sizeof(btns) / sizeof(btns[0]);

// Joystick module (Elegoo): power it from 3V3, NOT 5V.
// VRx/VRy must be on ADC1 pins (32-39): ADC2 stops working when Wi-Fi is on.
const uint8_t JOY_X  = 34;   // VRx
const uint8_t JOY_Y  = 35;   // VRy
const uint8_t JOY_SW = 32;   // SW (push button, pulled to GND when pressed)
const int  DEADZONE = 600;   // of 4095: ignore small movements around center
const bool INVERT_X = false; // flip if left/right are swapped
const bool INVERT_Y = false; // flip if forward/back are swapped
int  joyCenterX = 2048, joyCenterY = 2048;
char joyLast = 'S';
bool swLast = false;

const char PAGE[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<style>
 body{font-family:sans-serif;text-align:center;margin:0;padding:16px;
      -webkit-user-select:none;user-select:none;-webkit-touch-callout:none}
 .pad{display:grid;grid-template-columns:repeat(3,1fr);gap:12px;max-width:420px;margin:auto}
 button{height:100px;font-size:28px;border-radius:16px;border:0;background:#2b6cb0;color:#fff;
        touch-action:none}
 button:active{background:#1a365d}
 .stop{background:#c53030}
</style></head><body>
<h2>Robot controller</h2>
<div class="pad">
 <span></span><button data-c="F">&#9650;</button><span></span>
 <button data-c="L">&#9664;</button><button class="stop" data-c="S">STOP</button><button data-c="R">&#9654;</button>
 <span></span><button data-c="B">&#9660;</button><span></span>
</div>
<script>
 let down=false;
 const send=c=>fetch('/cmd?c='+c).catch(()=>{});
 document.querySelectorAll('button').forEach(b=>{
   b.addEventListener('pointerdown',e=>{e.preventDefault();down=true;send(b.dataset.c);});
   ['pointerup','pointercancel','pointerleave'].forEach(ev=>
     b.addEventListener(ev,()=>{if(down){down=false;send('S');}}));
   b.addEventListener('contextmenu',e=>e.preventDefault());
 });
</script></body></html>
)HTML";

void sendCmd(char c) {
  if (USE_BT && SerialBT.connected(0)) SerialBT.write(c);
  Serial.println(c);
}

int readAvg(uint8_t pin) {                      // average to smooth ADC noise
  long sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(pin);
  return sum / 8;
}

// Dominant axis wins; inside the dead zone the stick means stop.
char joyCommand() {
  int dx = readAvg(JOY_X) - joyCenterX;
  int dy = readAvg(JOY_Y) - joyCenterY;
  if (INVERT_X) dx = -dx;
  if (INVERT_Y) dy = -dy;
  if (abs(dx) < DEADZONE && abs(dy) < DEADZONE) return 'S';
  if (abs(dy) >= abs(dx)) return dy > 0 ? 'F' : 'B';
  return dx > 0 ? 'R' : 'L';
}

void handleCmd() {
  String c = server.arg("c");
  if (c.length() == 1 && strchr("FBLRS", c[0])) {
    sendCmd(c[0]);
    server.send(204);
  } else {
    server.send(400, "text/plain", "bad command");
  }
}

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < N; i++) pinMode(btns[i].pin, INPUT_PULLUP);

  pinMode(JOY_SW, INPUT_PULLUP);
  delay(300);                                 // keep hands off the stick at power-up
  joyCenterX = readAvg(JOY_X);                // calibrate the resting center
  joyCenterY = readAvg(JOY_Y);
  Serial.printf("Joystick center: X=%d Y=%d\n", joyCenterX, joyCenterY);

  if (USE_BT) SerialBT.begin("ESP32-controller", true);   // true = Bluetooth master
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Web page at http://");
  Serial.println(WiFi.softAPIP());            // 192.168.4.1

  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/cmd", handleCmd);
  server.begin();
}

void loop() {
  server.handleClient();

  // Reconnect to the HC-06 every 5 s if the link is down (connect() blocks briefly).
  static unsigned long lastTry = 0;
  if (USE_BT && !SerialBT.connected(0) && millis() - lastTry > 5000) {
    lastTry = millis();
    Serial.println("Connecting to HC-06...");
    SerialBT.connect(TARGET_NAME);
  }

  // Bench test: show raw joystick readings twice a second.
  static unsigned long lastRaw = 0;
  if (!USE_BT && millis() - lastRaw > 500) {
    lastRaw = millis();
    Serial.printf("raw X=%d Y=%d SW=%d\n", readAvg(JOY_X), readAvg(JOY_Y), digitalRead(JOY_SW));
  }

  // Joystick: send a command only when the direction changes.
  char jc = joyCommand();
  if (jc != joyLast) {
    joyLast = jc;
    sendCmd(jc);
  }
  bool sw = (digitalRead(JOY_SW) == LOW);       // stick pressed down = stop
  if (sw && !swLast) sendCmd('S');
  swLast = sw;

  // Physical buttons: command on press, 'S' on release.
  for (int i = 0; i < N; i++) {
    bool pressed = (digitalRead(btns[i].pin) == LOW);
    if (pressed != btns[i].last) {
      delay(15);                                // crude debounce
      pressed = (digitalRead(btns[i].pin) == LOW);
      if (pressed != btns[i].last) {
        btns[i].last = pressed;
        sendCmd(pressed ? btns[i].cmd : 'S');
      }
    }
  }
}

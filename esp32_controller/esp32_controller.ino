// ESP32 controller for an HC-06 robot/receiver.
//
//   iPhone (Safari) --Wi-Fi--> ESP32 --Bluetooth Classic--> HC-06 --> Arduino
//   joystick / buttons -------^
//
// Everything is treated as four virtual buttons: F (forward), B (back), L (left),
// R (right). The ESP32 sends one line whenever the set of held buttons changes:
//   "F"  "B"  "L"  "R"      one button held
//   "FR" "FL" "BR" "BL"     two held (joystick on a diagonal)
//   "S"                     nothing held (neutral / stop)
// A receiver just checks whether the line contains each letter. While connected the
// current line is also repeated every REPEAT_MS, so the receiver can stop if the lines
// stop arriving (lost link).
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

const uint8_t F_BIT = 1, B_BIT = 2, L_BIT = 4, R_BIT = 8;   // the four virtual buttons

struct Btn { uint8_t pin; uint8_t bit; };
Btn btns[] = { {13, F_BIT}, {14, B_BIT}, {27, L_BIT}, {26, R_BIT} };
const int N = sizeof(btns) / sizeof(btns[0]);

const unsigned long STABLE_MS = 40;    // a new state must hold this long before it is sent
const unsigned long REPEAT_MS = 250;   // resend the current state this often (0 = off)

// Joystick module (Elegoo): power it from 3V3, NOT 5V.
// VRx/VRy must be on ADC1 pins (32-39): ADC2 stops working when Wi-Fi is on.
const uint8_t JOY_X  = 34;   // VRx
const uint8_t JOY_Y  = 35;   // VRy
const uint8_t JOY_SW = 32;   // SW (push button, pulled to GND when pressed)
const int  DEADZONE = 600;   // of 4095: stick closer than this to center = neutral
// Angle from an axis (degrees). Within this of straight up/down/left/right = ONE button;
// further from the axes = TWO buttons (diagonal). 25 -> diagonals cover 25..65 degrees.
const float AXIS_ANGLE = 25.0;
const bool INVERT_X = false; // flip if left/right are swapped
const bool INVERT_Y = false; // flip if forward/back are swapped
int  joyCenterX = 2048, joyCenterY = 2048;
uint8_t webMask = 0;         // buttons held on the web page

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

// Send the held-button set as one line, e.g. "FR", or "S" when nothing is held.
void sendState(uint8_t mask, bool log) {
  String s;
  if (mask & F_BIT) s += 'F';
  if (mask & B_BIT) s += 'B';
  if (mask & L_BIT) s += 'L';
  if (mask & R_BIT) s += 'R';
  if (s.length() == 0) s = "S";
  if (USE_BT && SerialBT.connected(0)) {
    SerialBT.print(s);
    SerialBT.print('\n');
  }
  if (log) Serial.println(s);
}

int readAvg(uint8_t pin) {                      // average to smooth ADC noise
  long sum = 0;
  for (int i = 0; i < 8; i++) sum += analogRead(pin);
  return sum / 8;
}

// Joystick -> held buttons. Neutral = none; near an axis = one; between axes = two.
uint8_t joyMask() {
  float dx = readAvg(JOY_X) - joyCenterX;
  float dy = readAvg(JOY_Y) - joyCenterY;
  if (INVERT_X) dx = -dx;
  if (INVERT_Y) dy = -dy;
  if (sqrtf(dx * dx + dy * dy) < DEADZONE) return 0;
  float a = atan2f(fabsf(dy), fabsf(dx)) * 180.0f / PI;   // 0 = pure X, 90 = pure Y
  uint8_t m = 0;
  if (a < 90.0f - AXIS_ANGLE) m |= (dx > 0) ? R_BIT : L_BIT;   // X counts
  if (a > AXIS_ANGLE)         m |= (dy > 0) ? F_BIT : B_BIT;   // Y counts
  return m;
}

// Everything that can hold a button, combined. Pressing the stick down = force stop.
uint8_t readInputs() {
  if (digitalRead(JOY_SW) == LOW) return 0;
  uint8_t m = joyMask() | webMask;
  for (int i = 0; i < N; i++)
    if (digitalRead(btns[i].pin) == LOW) m |= btns[i].bit;
  return m;
}

void handleCmd() {
  String c = server.arg("c");
  if (c.length() == 1 && strchr("FBLRS", c[0])) {
    switch (c[0]) {
      case 'F': webMask = F_BIT; break;
      case 'B': webMask = B_BIT; break;
      case 'L': webMask = L_BIT; break;
      case 'R': webMask = R_BIT; break;
      default:  webMask = 0;     break;   // 'S'
    }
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

  // Held-button state: send when it changes (and has been steady for STABLE_MS),
  // and repeat it every REPEAT_MS while connected.
  static uint8_t pending = 0, sent = 0;
  static unsigned long pendingSince = 0, lastSend = 0;
  uint8_t now = readInputs();
  if (now != pending) { pending = now; pendingSince = millis(); }
  if (pending != sent && millis() - pendingSince >= STABLE_MS) {
    sent = pending;
    sendState(sent, true);
    lastSend = millis();
  } else if (REPEAT_MS && millis() - lastSend >= REPEAT_MS) {
    sendState(sent, false);
    lastSend = millis();
  }
}

// ESP32 controller for an HC-06 sensor, compatible with ../controller.py.
//
//   iPhone (Safari) --Wi-Fi--> ESP32 --Bluetooth Classic--> HC-06 --> Arduino Mega
//   joystick / buttons -------^
//
// It speaks the same protocol as controller.py, mapped for the Bluetooth car sketch
// (hc-06-bluetooth-main student/AIIT_Bluetooth): UP forward, DOWN backward, LEFT /
// RIGHT turn, K or L stop, any "... RELEASED" stop. One text line per button event,
// each ending in "\n":
//
//     pressed:  UP  DOWN  LEFT  RIGHT  K  L
//     let go:   UP RELEASED  DOWN RELEASED  ...  L RELEASED
//
// Only one button is ever held at a time (see pickOne()), because the car stops on
// any release.
//
// plus a blank line every 5 s when idle (keeps the link awake; the Mega ignores it).
// Lines the sensor sends back (its send() calls) print on the serial monitor.
//
// Inputs, all treated as the same six buttons:
//   joystick   up/down/left/right = UP/DOWN/LEFT/RIGHT; on a diagonal the direction
//              already held is kept; neutral = none; pressing the stick down (SW) = K
//   buttons    wired to the ESP32 (see BTNS below)
//   web page   served on the ESP32's own Wi-Fi network (works from an iPhone)
//
// Needs the original ESP32 (WROOM/WROVER): S2/S3/C3 have no Bluetooth Classic.
// Arduino IDE: Tools > Partition Scheme > "Huge APP".

#include <WiFi.h>
#include <WebServer.h>
#include "BluetoothSerial.h"
#include <math.h>

// ---- settings ----

const char* TARGET_NAME = "AIIT-08";        // the sensor's name: SENSOR_NAME in ../sensor_config.txt
const char* BT_PIN      = "1234";           // HC-06 pairing PIN
const char* AP_SSID     = "RobotCtrl";      // the ESP32's own Wi-Fi network (for the web page)
const char* AP_PASS     = "robot1234";      // must be 8+ characters

// false = bench test with no HC-06: the lines that would be sent only print on the
// serial monitor, along with raw joystick values. Set true to use the HC-06.
const bool USE_BT = true; 

const unsigned long STABLE_MS     = 40;     // a new state must hold this long before it is sent
const unsigned long KEEPALIVE_MS  = 5000;   // blank line when idle (same as controller.py)
const unsigned long WEB_TIMEOUT_MS = 1000;  // web button counts as released if the page goes quiet

// ---- the six buttons (same names as controller.py) ----

const uint8_t BTN_COUNT = 6;
const char* NAMES[BTN_COUNT] = { "UP", "DOWN", "LEFT", "RIGHT", "K", "L" };
const uint8_t UP_BIT = 1, DOWN_BIT = 2, LEFT_BIT = 4, RIGHT_BIT = 8, K_BIT = 16, L_BIT = 32;

// Physical buttons: one leg to the pin, other leg to GND (INPUT_PULLUP, no resistor).
// Pins are GPIO numbers (the "D" numbers on an Elegoo ESP32 board).
struct Btn { uint8_t pin; uint8_t bit; };
Btn BTNS[] = { {13, UP_BIT}, {14, DOWN_BIT}, {27, LEFT_BIT}, {26, RIGHT_BIT}, {18, K_BIT}, {19, L_BIT} };
const int N = sizeof(BTNS) / sizeof(BTNS[0]);

// Joystick module (Elegoo): power it from 3V3, NOT 5V.
// VRx/VRy must be on ADC1 pins (32-39): ADC2 stops working when Wi-Fi is on.
const uint8_t JOY_X  = 32;   // left/right axis = VRy (D32): low = RIGHT, high = LEFT
const uint8_t JOY_Y  = 35;   // forward/back axis = VRx (D35): low = UP (forward), high = DOWN
const uint8_t JOY_SW = 33;   // SW (push button, pulled to GND when pressed) = K
const int   DEADZONE = 600;  // of 4095: stick closer than this to center = neutral
// Angle from an axis (degrees). Within this of straight up/down/left/right = ONE button;
// further from the axes = TWO buttons (diagonal). 25 -> diagonals cover 25..65 degrees.
const float AXIS_ANGLE = 25.0;
const bool INVERT_X = false; // left/right flipped: VRy low = LEFT, high = RIGHT
const bool INVERT_Y = true;  // VRx low = UP
int joyCenterX = 2048, joyCenterY = 2048;

// ---- state ----

BluetoothSerial SerialBT;
WebServer server(80);
uint8_t webMask = 0;                       // buttons held on the web page
unsigned long webSeen[BTN_COUNT] = {0};    // last time the page said each one was held

const char PAGE[] PROGMEM = R"HTML(
<!DOCTYPE html><html><head>
<meta name="viewport" content="width=device-width,initial-scale=1,user-scalable=no">
<style>
 body{font-family:sans-serif;text-align:center;margin:0;padding:16px;
      -webkit-user-select:none;user-select:none;-webkit-touch-callout:none}
 .pad{display:grid;grid-template-columns:repeat(3,1fr);gap:12px;max-width:420px;margin:auto}
 button{height:90px;font-size:26px;border-radius:16px;border:0;background:#2b6cb0;color:#fff;
        touch-action:none}
 button:active{background:#1a365d}
 .k{background:#d64545}.l{background:#e0a526}.stop{background:#555;font-size:18px}
</style></head><body>
<h2>Controller</h2>
<div class="pad">
 <span></span><button data-b="UP">&#9650;</button><span></span>
 <button data-b="LEFT">&#9664;</button><button class="stop" data-b="STOP">release all</button><button data-b="RIGHT">&#9654;</button>
 <button class="k" data-b="K">K</button><button data-b="DOWN">&#9660;</button><button class="l" data-b="L">L</button>
</div>
<script>
 const held={};
 const send=(b,s)=>fetch('/btn?b='+b+'&s='+s).catch(()=>{});
 document.querySelectorAll('button').forEach(el=>{
   const b=el.dataset.b;
   el.addEventListener('pointerdown',e=>{
     e.preventDefault();
     if(b==='STOP'){for(const k in held){clearInterval(held[k]);delete held[k];} send(b,1);return;}
     if(held[b])return;
     send(b,1); held[b]=setInterval(()=>send(b,1),300);   // keep saying "still held"
   });
   ['pointerup','pointercancel','pointerleave'].forEach(ev=>el.addEventListener(ev,()=>{
     if(held[b]){clearInterval(held[b]);delete held[b];send(b,0);}
   }));
   el.addEventListener('contextmenu',e=>e.preventDefault());
 });
</script></body></html>
)HTML";

// ---- sending (controller.py protocol) ----

void sendLine(const String& text) {
  if (USE_BT) { SerialBT.print(text); SerialBT.print('\n'); }
  Serial.println("-> " + text);
}

// Let go first, then press, so moving UP -> RIGHT never briefly holds both by accident.
void sendChanges(uint8_t from, uint8_t to) {
  for (int i = 0; i < BTN_COUNT; i++)
    if ((from >> i & 1) && !(to >> i & 1)) sendLine(String(NAMES[i]) + " RELEASED");
  for (int i = 0; i < BTN_COUNT; i++)
    if (!(from >> i & 1) && (to >> i & 1)) sendLine(NAMES[i]);
}

// ---- inputs ----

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
  if (a < 90.0f - AXIS_ANGLE) m |= (dx > 0) ? RIGHT_BIT : LEFT_BIT;   // X counts
  if (a > AXIS_ANGLE)         m |= (dy > 0) ? UP_BIT : DOWN_BIT;      // Y counts
  return m;
}

// The car sketch (hc-06-bluetooth-main student/AIIT_Bluetooth) runs ONE command at a
// time: UP/DOWN/LEFT/RIGHT drive, K or L stop, and ANY "... RELEASED" line stops the
// motors. So the sensor must never see two buttons held: releasing one would stop the
// car while the other is still held. Reduce everything held to a single button:
//   K, then L (stop buttons) win; a direction already being sent keeps going (so a
//   joystick drifting into a diagonal doesn't flip); otherwise UP, DOWN, LEFT, RIGHT.
// Letting go of K while the stick is still pushed resumes that direction.
uint8_t pickOne(uint8_t mask, uint8_t current) {
  if (mask & K_BIT) return K_BIT;
  if (mask & L_BIT) return L_BIT;
  if (mask & current) return current;
  for (int i = 0; i < 4; i++)                   // UP, DOWN, LEFT, RIGHT
    if (mask >> i & 1) return 1 << i;
  return 0;
}

uint8_t readInputs() {
  for (int i = 0; i < BTN_COUNT; i++)           // web button the page stopped refreshing
    if ((webMask >> i & 1) && millis() - webSeen[i] > WEB_TIMEOUT_MS) webMask &= ~(1 << i);
  uint8_t m = joyMask() | webMask;
  if (digitalRead(JOY_SW) == LOW) m |= K_BIT;
  for (int i = 0; i < N; i++)
    if (digitalRead(BTNS[i].pin) == LOW) m |= BTNS[i].bit;
  return m;
}

void handleBtn() {
  String b = server.arg("b");
  bool down = server.arg("s") == "1";
  if (b == "STOP") { webMask = 0; server.send(204); return; }
  for (int i = 0; i < BTN_COUNT; i++) {
    if (b == NAMES[i]) {
      if (down) { webMask |= (1 << i); webSeen[i] = millis(); }
      else      { webMask &= ~(1 << i); }
      server.send(204);
      return;
    }
  }
  server.send(400, "text/plain", "bad button");
}

// ---- setup / loop ----

void setup() {
  Serial.begin(115200);
  for (int i = 0; i < N; i++) pinMode(BTNS[i].pin, INPUT_PULLUP);

  pinMode(JOY_SW, INPUT_PULLUP);
  delay(300);                                 // keep hands off the stick at power-up
  joyCenterX = readAvg(JOY_X);                // calibrate the resting center
  joyCenterY = readAvg(JOY_Y);
  Serial.printf("Joystick center: X=%d Y=%d\n", joyCenterX, joyCenterY);

  if (USE_BT) {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
    SerialBT.setPin(BT_PIN, strlen(BT_PIN));  // Arduino-ESP32 core 3.x
#else
    SerialBT.setPin(BT_PIN);                  // core 2.x
#endif
    SerialBT.begin("ESP32-controller", true); // true = Bluetooth master
  }
  WiFi.softAP(AP_SSID, AP_PASS);
  Serial.print("Web page at http://");
  Serial.println(WiFi.softAPIP());            // 192.168.4.1

  server.on("/", []() { server.send_P(200, "text/html", PAGE); });
  server.on("/btn", handleBtn);
  server.begin();
  Serial.println(USE_BT ? "Bluetooth on: connecting to the sensor."
                        : "Bench test (USE_BT = false): nothing is sent over Bluetooth.");
}

void loop() {
  server.handleClient();

  bool linkUp = !USE_BT || SerialBT.connected(0);

  static bool wasUp = false;                    // say when the link comes up or drops
  if (USE_BT && linkUp != wasUp) {
    Serial.println(linkUp ? "Connected to the sensor." : "Link lost.");
    if (linkUp) sendLine("K RELEASED");         // car stops on any release: start from a known stop
    wasUp = linkUp;
  }

  // Reconnect to the sensor every 5 s if the link is down (connect() blocks briefly).
  static unsigned long lastTry = 0;
  if (!linkUp && millis() - lastTry > 5000) {
    lastTry = millis();
    Serial.printf("Connecting to %s...\n", TARGET_NAME);
    SerialBT.connect(TARGET_NAME);
  }

  // Lines the sensor sends back (its send() calls).
  static String rx;
  while (USE_BT && SerialBT.available()) {
    char c = SerialBT.read();
    if (c == '\n' || c == '\r') {
      rx.trim();
      if (rx.length()) Serial.println("<- " + rx);
      rx = "";
    } else {
      rx += c;
    }
  }

  // Bench test: show raw joystick readings twice a second.
  static unsigned long lastRaw = 0;
  if (!USE_BT && millis() - lastRaw > 500) {
    lastRaw = millis();
    Serial.printf("raw X=%d Y=%d SW=%d\n", readAvg(JOY_X), readAvg(JOY_Y), digitalRead(JOY_SW));
  }

  // Held buttons -> press / release lines. `sent` is what the sensor believes is held.
  static uint8_t pending = 0, sent = 0;
  static unsigned long pendingSince = 0, lastSend = 0;
  uint8_t now = pickOne(readInputs(), pending);   // at most one button, see pickOne()
  if (now != pending) { pending = now; pendingSince = millis(); }
  if (!linkUp) {
    sent = 0;                                   // after reconnecting, held buttons press again
  } else if (pending != sent && millis() - pendingSince >= STABLE_MS) {
    sendChanges(sent, pending);
    sent = pending;
    lastSend = millis();
  } else if (USE_BT && millis() - lastSend >= KEEPALIVE_MS) {
    SerialBT.print('\n');                       // blank line: keeps the link out of sniff mode
    lastSend = millis();
  }
}

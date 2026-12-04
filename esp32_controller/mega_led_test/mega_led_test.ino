// LED test receiver for the ESP32 controller (Arduino Mega 2560 + HC-06).
//
// Understands the same lines as ../../controller.py (and the ESP32 controller):
//     pressed:  UP  DOWN  LEFT  RIGHT  K  L
//     let go:   UP RELEASED  DOWN RELEASED  ...  L RELEASED
// Each button lights its LED while it is held, so you can see the inputs arrive.
//
// Wiring (each LED: long leg -> pin, short leg -> 220-330 ohm resistor -> GND):
//   UP (forward)  -> pin 2        DOWN (backward) -> pin 3
//   LEFT          -> pin 4        RIGHT           -> pin 5
//   K (stick press) -> pin 6      L               -> pin 7     (optional)
// HC-06: TXD -> pin 19, RXD <- pin 18 through a voltage divider, VCC -> 5V, GND -> GND.
//
// Self-contained: it does not use or change the student starter sketch.
// USB Serial Monitor at 115200 shows each line received.

struct Led { const char* name; uint8_t pin; };
Led LEDS[] = { {"UP", 2}, {"DOWN", 3}, {"LEFT", 4}, {"RIGHT", 5}, {"K", 6}, {"L", 7} };
const int N = sizeof(LEDS) / sizeof(LEDS[0]);

String incoming = "";

void handleLine(String m) {
  m.trim();
  m.toUpperCase();
  bool released = m.endsWith(" RELEASED");
  if (released) m = m.substring(0, m.length() - 9);   // drop " RELEASED"
  m.trim();
  for (int i = 0; i < N; i++) {
    if (m == LEDS[i].name) {
      digitalWrite(LEDS[i].pin, released ? LOW : HIGH);
      String reply = m + (released ? " OFF" : " ON");
      Serial1.println(reply);                          // shows up as "<- UP ON" on the ESP32 monitor
      Serial.println("Got> " + reply);
      return;
    }
  }
  Serial.println("Got> (unknown) " + m);
}

void setup() {
  Serial.begin(115200);
  Serial1.begin(9600);                                 // HC-06 factory speed
  for (int i = 0; i < N; i++) {
    pinMode(LEDS[i].pin, OUTPUT);
    digitalWrite(LEDS[i].pin, LOW);
  }
  Serial.println("LED test ready.");
}

void loop() {
  while (Serial1.available()) {
    char c = Serial1.read();
    if (c == '\n' || c == '\r') {
      incoming.trim();
      if (incoming.length() > 0) handleLine(incoming);  // blank keepalive lines are ignored
      incoming = "";
    } else {
      incoming += c;
    }
  }
}

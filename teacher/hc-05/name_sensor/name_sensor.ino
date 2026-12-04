// Teacher tool: give the HC-05 a new Bluetooth name, then stop.
// Upload it with teacher/hc-05/name_sensor.py, which writes the name into
// sensor_name.h. The HC-05 keeps the name after power-off.
//
// The HC-05 accepts AT commands only in AT mode: hold its KEY/EN pin high
// (3.3V) while powering it up, or hold its button. The LED then blinks
// slowly (about every 2 s) and the module talks at 38400 baud. Every AT
// command must end with CR LF.

#include <Arduino.h>
#include "sensor_name.h"  // #define SENSOR_NAME "AIIT-YOURNAME"

const long BT_BAUD = 38400;   // HC-05 AT-mode speed
const long USB_BAUD = 115200;

// Collect what the HC-05 says for a while.
String readHC05(unsigned long ms) {
  String reply;
  unsigned long end = millis() + ms;
  while (millis() < end) {
    while (Serial1.available()) reply += (char)Serial1.read();
  }
  return reply;
}

void setup() {
  Serial.begin(USB_BAUD);
  Serial1.begin(BT_BAUD);
  delay(1000);  // give the HC-05 time to start

  Serial1.print("AT\r\n");
  if (readHC05(1200).indexOf("OK") < 0) {
    Serial.println("HC-05 didn't answer AT. It is not in AT mode (hold KEY/EN");
    Serial.println("high at power-up), or check wiring. Name not changed.");
    return;
  }
  Serial1.print("AT+NAME=");
  Serial1.print(SENSOR_NAME);
  Serial1.print("\r\n");
  String reply = readHC05(1500);
  if (reply.indexOf("OK") >= 0) {
    Serial.print("Sensor name: ");
    Serial.println(SENSOR_NAME);
  } else {
    Serial.print("Rename failed. HC-05 replied: ");
    Serial.println(reply);
  }
}

void loop() {}

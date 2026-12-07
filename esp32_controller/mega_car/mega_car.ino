// Bluetooth car (Arduino Mega 2560 + HC-06 + L293D), driven by the ESP32 controller
// (../esp32_controller.ino) or the Mac controller (../../controller.py).
//
// Based on the car sketch in hc-06-bluetooth-main/student/AIIT_Bluetooth: same pins,
// same moves. Wiring: open wiring.html in this folder.
//
// HOW THE TWO SIDES MATCH
//   The controller only sends button names, one line each:
//       pressed:  UP  DOWN  LEFT  RIGHT  K  L
//       let go:   UP RELEASED  DOWN RELEASED  ...  L RELEASED
//   It holds at most one button at a time. Everything the car DOES with a button
//   is decided here, in onMessage() below. Change the pins, the moves or which button
//   does what in this file only; the ESP32 needs no change.
//
// Upload from the project root:   .venv/bin/pio run -d esp32_controller/mega_car -t upload
// Serial Monitor at 115200 shows every line received and sent.

#include "AIITBluetooth.h"

// ---- 1. PINS: Mega pin -> L293D input (see wiring.html) ----
const int LEFT_1  = 8;    // L293D IN1 (chip pin 2)   left motor
const int LEFT_2  = 9;    // L293D IN2 (chip pin 7)   left motor
const int RIGHT_1 = 10;   // L293D IN3 (chip pin 10)  right motor
const int RIGHT_2 = 11;   // L293D IN4 (chip pin 15)  right motor
// L293D EN1 (chip pin 1) and EN2 (chip pin 9) are wired to 5V: motors always enabled.

void setup() {
  bluetoothBegin();       // keep this first

  pinMode(LEFT_1, OUTPUT);
  pinMode(LEFT_2, OUTPUT);
  pinMode(RIGHT_1, OUTPUT);
  pinMode(RIGHT_2, OUTPUT);

  stopMotors();
  send("Bluetooth car ready!");
}

void loop() {
  bluetoothUpdate();      // keep this; it reads the controller's lines
}

// ---- 2. MOVES: one motor = two pins. LOW/HIGH = one way, HIGH/LOW = the other ----
// If a motor spins the wrong way, swap its two wires on the L293D outputs
// (or swap LOW/HIGH for that motor in every move below).

void setMotors(int l1, int l2, int r1, int r2) {
  digitalWrite(LEFT_1, l1);
  digitalWrite(LEFT_2, l2);
  digitalWrite(RIGHT_1, r1);
  digitalWrite(RIGHT_2, r2);
}

void stopMotors() { setMotors(LOW,  LOW,  LOW,  LOW);  }   // both off
void forward()    { setMotors(LOW,  HIGH, LOW,  HIGH); }   // both forward
void backward()   { setMotors(HIGH, LOW,  HIGH, LOW);  }   // both backward
void turnLeft()   { setMotors(HIGH, LOW,  LOW,  HIGH); }   // left back, right fwd: spins the car left
void turnRight()  { setMotors(LOW,  HIGH, HIGH, LOW);  }   // left fwd, right back: spins the car right

// ---- 3. BUTTONS: what each controller button does ----

void onMessage(String message) {
  message.trim();
  message.toUpperCase();

  if (message == "UP") {
    forward();
    send("Moving forward");
  } else if (message == "DOWN") {
    backward();
    send("Moving backward");
  } else if (message == "LEFT") {
    turnLeft();
    send("Turning left");
  } else if (message == "RIGHT") {
    turnRight();
    send("Turning right");
  } else if (message == "K" || message == "L") {   // stick press / L button
    stopMotors();
    send("Motors stopped");
  } else if (message.endsWith("RELEASED")) {       // any button let go
    stopMotors();
    send("Motors stopped");
  }
}

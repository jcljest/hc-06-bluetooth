# ESP32 controller for the HC-06

One ESP32 sends the set of held buttons to an HC-06 over Bluetooth Classic.
Everything is treated as four virtual buttons: F (forward), B (back), L (left),
R (right). Input comes from:

- a web page the ESP32 serves on its own Wi-Fi network (works from an iPhone,
  no app and no Bluetooth on the phone), and
- a joystick and physical buttons wired to the ESP32.

```
iPhone (Safari) --Wi-Fi--> ESP32 --Bluetooth Classic--> HC-06 --> Arduino
joystick / buttons -------^
```

The HC-06 can only accept connections, so the ESP32 is the Bluetooth master.
It needs the original ESP32 (WROOM/WROVER); the S2, S3 and C3 have no
Bluetooth Classic.

## What it sends

One text line each time the set of held buttons changes (and every 250 ms while
connected, so a receiver can stop if the lines stop arriving):

| Line | Meaning |
|---|---|
| `F` `B` `L` `R` | that button held |
| `FR` `FL` `BR` `BL` | two held (joystick on a diagonal) |
| `S` | nothing held (stick at neutral, or stick pressed down) |

Joystick: closer to center than `DEADZONE` = nothing held; within `AXIS_ANGLE`
(25 degrees) of straight up/down/left/right = one button; between those angles
= two buttons. Physical buttons and the web page add to the same set. Pressing
the stick down (SW) forces `S`. A receiver just checks whether the line
contains each letter.

## Wiring

Each button goes between a GPIO and GND (no resistor; the sketch uses
`INPUT_PULLUP`): GPIO 13 = F, 14 = B, 27 = L, 26 = R. Avoid GPIOs 34-39
(no internal pull-up).

Joystick module (Elegoo): +5V pin -> ESP32 **3V3** (not 5 V), GND -> GND,
VRx -> GPIO 34, VRy -> GPIO 35, SW -> GPIO 32. VRx/VRy must be on ADC1 pins
(32-39) because ADC2 stops working when Wi-Fi is on. Tilt the stick to hold
F/B/L/R (two at a diagonal); neutral sends `S`. Keep your
hands off the stick at power-up (it calibrates its center). If directions are
reversed, flip `INVERT_X` / `INVERT_Y` in the sketch.

The wiring is drawn in `circuit.html` (open it in a browser).

## Build and upload

From the project root:

    .venv/bin/pio run -d esp32_controller                 # compile
    .venv/bin/pio run -d esp32_controller -t upload       # flash the ESP32

In Arduino IDE, open `esp32_controller.ino` and set Tools > Partition Scheme to
**Huge APP** (Wi-Fi + Bluetooth does not fit the default).

## Bench test without an HC-06

`USE_BT` at the top of the sketch is `false` by default: the ESP32 does not
touch Bluetooth, prints every line it would send (`F`, `FR`, `S`, ...),
and prints raw joystick readings (`raw X=… Y=… SW=…`) twice a second. Upload,
open the serial monitor (`.venv/bin/pio device monitor -d esp32_controller -b
115200`), move the stick and press the buttons. Set `USE_BT = true` and
re-upload when the HC-06 is ready.

## Use

1. Power the HC-06. Disconnect any phone or computer paired to it (it accepts
   one connection).
2. Power the ESP32. The serial monitor (115200) prints `Connecting to
   HC-06...`; the HC-06 LED goes solid once linked.
3. On the phone, join Wi-Fi **RobotCtrl** (password in the sketch), stay
   connected if iOS says there is no internet, and open `http://192.168.4.1`.
4. Hold a button: its letter is sent while it is held, `S` when released.

## Settings (top of `esp32_controller.ino`)

- `TARGET_NAME`: the HC-06's Bluetooth name. If connecting by name fails,
  connect by MAC address instead: `SerialBT.connect(mac)`.
- `AP_SSID` / `AP_PASS`: the ESP32's Wi-Fi network (password 8+ characters).

## Status

Compiles with PlatformIO (`pio run -d esp32_controller`). Not yet tested on
hardware (joystick direction and dead zone need tuning on the real module). The receiver sketch (the Arduino reading the characters) is not part
of this folder yet.

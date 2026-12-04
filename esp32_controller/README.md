# ESP32 controller for the HC-06 sensor

An optional, hardware version of `../controller.py`. One ESP32 connects to the
sensor's HC-06 over Bluetooth Classic and sends the **same lines** the Mac
controller window sends. It is mapped for the Bluetooth car sketch (the
L293D motor version of `student/AIIT_Bluetooth/AIIT_Bluetooth.ino`), which
works with no changes.

```
iPhone (Safari) --Wi-Fi--> ESP32 --Bluetooth Classic--> HC-06 --> Arduino Mega
joystick / buttons -------^
```

The HC-06 can only accept connections, so the ESP32 is the Bluetooth master. It
needs the original ESP32 (WROOM/WROVER, e.g. the Elegoo ESP32); the S2, S3 and
C3 have no Bluetooth Classic.

## What it sends (same as controller.py)

One text line per button event, each ending in `\n`:

| Event | Line |
|---|---|
| pressed | `UP` `DOWN` `LEFT` `RIGHT` `K` `L` |
| let go | `UP RELEASED` `DOWN RELEASED` ... `L RELEASED` |
| idle for 5 s | a blank line (keeps the link awake; the Mega ignores it) |

What the car sketch does with them:

| Line | Car |
|---|---|
| `UP` | forward |
| `DOWN` | backward |
| `LEFT` / `RIGHT` | turn |
| `K` or `L` | stop |
| anything ending in `RELEASED` | stop |

Because **any** release stops the motors, the ESP32 only ever holds one button
at a time (`pickOne()` in the sketch). If several inputs are held, `K` wins, then
`L`, then the direction already being sent, then `UP`, `DOWN`, `LEFT`, `RIGHT`.
Switching direction sends the old release and then the new press. Letting go of
`K` while the stick is still pushed sends `K RELEASED` and then the direction
again, so the car carries on.

Lines the sensor sends back (its `send()` calls) print on the serial monitor as
`<- ...`. Lines sent print as `-> ...`.

All inputs drive the same six buttons:

- **Joystick:** up/down/left/right = `UP`/`DOWN`/`LEFT`/`RIGHT`. Closer to center
  than `DEADZONE` = nothing held. Within `AXIS_ANGLE` (25 degrees) of an axis =
  one button; between the axes (a diagonal) the direction already held is kept
  (from neutral straight into a diagonal: up/down wins over left/right).
  Pressing the stick down (SW) = `K`.
- **Wired buttons:** UP D13, DOWN D14, LEFT D27, RIGHT D26, K D18, L D19
  (one leg to the pin, other leg to GND; no resistor). Add only the ones you want.
- **Web page** on the ESP32's own Wi-Fi network: works from an iPhone, no app.
  Several buttons can be held at once (reduced to one, as above). If the page goes quiet for 1 s, its
  buttons count as released.

If the link drops while a button is held, the car never gets the release and
keeps its last command until the link comes back (the car sketch is not
changed, so this is the limit of an ESP32-only fix). When the ESP32 reconnects
it sends `K RELEASED` (a stop) first, then the presses for anything still held.

## Wiring

Pins are GPIO numbers; on an Elegoo ESP32 the "D" numbers are the same
(D13 = GPIO 13).

Joystick module: +5V pin -> ESP32 **3V3** (not 5 V), GND -> GND, VRx -> D32,
VRy -> D33, SW -> D25. VRx/VRy must be on ADC1 pins (32-39) because ADC2 stops
working when Wi-Fi is on. Keep your hands off the stick at power-up (it
calibrates its center). If directions are reversed, flip `INVERT_X` /
`INVERT_Y` in the sketch.

The full wiring, including the HC-06 and Mega side, is in `circuit.html` (open it
in a browser).

## Settings (top of `esp32_controller.ino`)

- `TARGET_NAME`: the sensor's Bluetooth name, the same as `SENSOR_NAME` in
  `../sensor_config.txt` (for example `AIIT-03`). Pair/connect by name works
  only while no Mac or phone is connected to that HC-06.
- `BT_PIN`: the HC-06 PIN (`1234`).
- `USE_BT`: `false` = bench test (below); `true` = connect to the sensor.
- `AP_SSID` / `AP_PASS`: the ESP32's Wi-Fi network for the web page (password 8+
  characters).

## Bench test without an HC-06

`USE_BT` is `false` by default: the ESP32 never touches Bluetooth, prints every
line it would send (`-> UP`, `-> UP RELEASED`, ...) and raw joystick readings
(`raw X=... Y=... SW=...`) twice a second. Upload, open the serial monitor, move
the stick and press the buttons. Set `USE_BT = true` and upload again when the
sensor is ready.

## The car (Mega receiver)

`mega_car/` is the Bluetooth car sketch for a Mega + HC-06 + L293D, with the same
pins and moves as the car sketch in hc-06-bluetooth-main. The ESP32 only sends
button names, so to change what the car does (pins, moves, which button does
what) edit `mega_car/mega_car.ino` only. Wiring: open `mega_car/wiring.html`.

    .venv/bin/pio run -d esp32_controller/mega_car -t upload

## Test with LEDs (Mega receiver)

`mega_led_test/` is a small, self-contained Mega sketch for checking that the
inputs arrive. It understands the same lines as `controller.py` and lights an
LED while each button is held. It does not use or change the student sketch.

| Input | Mega pin |
|---|---|
| UP (forward) | 2 |
| DOWN (backward) | 3 |
| LEFT | 4 |
| RIGHT | 5 |
| K (stick press) | 6 (optional) |
| L | 7 (optional) |

Each LED: long leg to the pin, short leg through a 220-330 ohm resistor to GND.
It also sends `UP ON` / `UP OFF` back, which show as `<- UP ON` on the ESP32
monitor. Setup, from the project root:

1. Name the HC-06 (teacher tool; nothing may be connected to it over
   Bluetooth). This puts the student starter back on the Mega:

       .venv/bin/python teacher/hc-06/name_sensor.py aiit-yourname

2. Upload the LED test to the Mega (after naming):

       .venv/bin/pio run -d esp32_controller/mega_led_test -t upload

3. In `esp32_controller.ino` set `TARGET_NAME` to that name and `USE_BT = true`,
   then upload to the ESP32 (below). Keep personal settings out of commits.
4. Power the HC-06, make sure no Mac or phone is connected to it, and watch the
   ESP32 monitor: `Connecting to <name>...` then `Connected to the sensor.`
   Move the stick: the LEDs should follow (one at a time).

## Build and upload

From the project root:

    .venv/bin/pio run -d esp32_controller                  # compile
    .venv/bin/pio run -d esp32_controller -t upload        # flash the ESP32
    .venv/bin/pio device monitor -d esp32_controller -b 115200

With a Mega and an ESP32 plugged in at the same time, add `--upload-port` (and
`--port` for the monitor) with the ESP32's port, for example
`/dev/cu.usbserial-0001`; `ls /dev/cu.usb*` lists them. Close any serial monitor
before uploading: an open monitor blocks the port.

If the upload hangs at "Connecting...", hold the board's BOOT button. In Arduino
IDE, open `esp32_controller.ino` and set Tools > Partition Scheme to **Huge APP**.

## Use

1. Power the sensor (HC-06). Make sure no Mac or phone is connected to it (it
   accepts one connection).
2. Power the ESP32. The monitor prints `Connecting to <name>...`; the HC-06 LED
   goes solid once linked.
3. Move the stick or press a button: the Mega's `onMessage()` runs as if the Mac
   controller had sent it: stick up drives forward, let go stops, press the
   stick (K) to stop.
4. Web page: join Wi-Fi **RobotCtrl**, stay connected if iOS says there is no
   internet, and open `http://192.168.4.1`.

## Status

Compiles with PlatformIO (`pio run -d esp32_controller`, and
`-d esp32_controller/mega_led_test`).

Tested on hardware: the HC-06 can be named with `teacher/hc-06/name_sensor.py`,
the Mega LED test uploads, and the ESP32 connects to the named HC-06 and prints
`Connected to the sensor.` Not yet verified: the joystick and button lines
reaching the Mega and lighting the LEDs, and the joystick direction and dead
zone on the real module (tune `INVERT_X`, `INVERT_Y`, `DEADZONE`).

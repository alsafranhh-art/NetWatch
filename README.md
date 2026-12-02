# NetWatch

A handheld Wi-Fi scanner and network checker built on an ESP32, with a 0.96" OLED, a joystick and a buzzer.

<img src="docs/qr.png" alt="QR code linking to this repo" width="160" align="right">

Scan the QR code to open this repo on your phone.

**New here? See [USAGE.md](docs/USAGE.md)** — a walkthrough of every screen with pictures of what the OLED shows and what to do.

![NetWatch wiring](docs/wiring.jpg)

## What it does

- **Scan Wi-Fi** lists nearby networks with signal bars, security type and channel. Open and WEP networks are marked unsafe.
- **Link Check** measures signal strength, ping to the router, packet loss and download speed. It warns you when the connection is bad.
- **Signal Detector** is a hot/cold finder: the buzzer beeps faster as you get closer to a chosen network.
- **IP Scanner** lists every device on your Wi-Fi. You can check a device for open ports.
- **Network Watch** learns the devices that normally belong on your network and alerts you when an unknown one joins.
- **Device Monitor** counts the phones and laptops connected to the NetWatch hotspot.
- **Phone Page** shows a QR code. Scan it with your phone to open a live status page (`http://192.168.4.1`, or `http://netwatch.local` on your home Wi-Fi).

Only scan networks and devices that you own or have permission to test.

## Parts

- ACEBOTT ESP32 Max V1.0 (or any ESP32 dev board)
- 0.96" OLED, SSD1306, I2C (address 0x3C)
- KY-023 joystick
- Active buzzer
- RGB LED and alert light (optional)

## Wiring

| Part | Pin | ESP32 |
|---|---|---|
| OLED | GND | GND |
| OLED | VCC | 5V |
| OLED | SCL | 22 |
| OLED | SDA | 21 |
| Joystick | GND | GND |
| Joystick | +5V | **3V3** (not 5V) |
| Joystick | VRx | 32 |
| Joystick | VRy | 33 |
| Joystick | SW | 16 |
| Buzzer | + | 17 |
| Buzzer | − | GND |
| RGB LED (optional) | R / G / B | 25 / 26 / 27 |
| Alert light (optional) | IN | 13 |

## Upload

1. Install [Arduino IDE 2](https://www.arduino.cc/en/software).
2. Add ESP32 support: **File → Preferences → Additional boards manager URLs**:
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
   Then install **esp32 by Espressif Systems** from the Boards Manager.
3. Install the libraries **Adafruit SSD1306** and **Adafruit GFX Library** from the Library Manager. The full list, with versions, is in [LIBRARIES.md](docs/LIBRARIES.md).
4. Open `NetWatch/NetWatch.ino`. Select **Tools → Board → esp32 → ESP32 Dev Module** and your board's COM port.
5. Click **Upload**.

The settings at the top of the sketch (hotspot name and password, alert limits) can be changed under `CUSTOMIZE HERE`.

## Tilt games

The [`games/`](games) folder has browser games you steer by tilting the board. They use the **`motion_sensor`** sketch: upload it, then open a game in **Chrome or Edge** (they use Web Serial), click **Connect ESP32**, hold the board level and press **Center**. Keyboard (arrows / WASD) also works if you have no sensor.

| Game | What you do |
|---|---|
| [sky-runner.html](games/sky-runner.html) | Fly a plane through a 3D city, grab rings, dodge buildings. |
| [tilt-flyer.html](games/tilt-flyer.html) | Tilt to fly through gaps between pillars. |
| [astro-tilt.html](games/astro-tilt.html) | Tilt a spaceship, shoot asteroids and saucers. |
| [tilt-maze.html](games/tilt-maze.html) | Tilt a wooden board to roll a ball to the goal. |

## Controls

| Joystick | Action |
|---|---|
| Up / Down | Move |
| Right / Left | Channel filter / back |
| Press | Select |

You can also control it from the Serial Monitor (115200 baud): `w` up, `s` down, `a` left/back, `d` right, `e` press.

**If the joystick fails:** a direction that stays stuck for more than 3 seconds is ignored, so the menu won't scroll by itself. If an axis is dead, the button takes over: tap = next, hold 0.6 s = select, hold 2 s = back.

## LED colours

| Colour | Meaning |
|---|---|
| White | Idle |
| Green | Connected, all good |
| Blue | Busy (scanning or testing) |
| Purple | Waiting for your phone |
| Yellow | Weak Wi-Fi signal |
| Red | Warning: bad link, new device, or too many devices |

# Motion Sensor

An ESP32 reads tilt (pitch and roll) from an MPU6050 motion sensor and streams it over USB. Four browser games use it as a controller: tilt the board to fly, steer and roll.

Part of the [Things That Think Workshop](../README.md).

## What it does

- Reads the MPU6050's accelerometer and turns it into **pitch** (tilt forward/back) and **roll** (tilt left/right) in degrees.
- At power-up it measures the board's resting position and treats that as zero, so **hold it still for a second** while it starts.
- Sends one line about 50 times a second: `pitch:12.3,roll:-4.5`
- Never gets stuck: if the sensor is unplugged or loose, it prints `MPU6050 not found - check wiring` with an I2C scan, and keeps retrying until it's back.

## Parts

- ESP32 dev board (ACEBOTT ESP32 Max V1.0 or any other)
- MPU6050 module (often sold as GY-521)

## Wiring

| MPU6050 | ESP32 |
|---|---|
| VCC | 3V3 |
| GND | GND |
| SDA | 21 |
| SCL | 22 |

These are the same I2C pins as the NetWatch OLED. Both can share them, because they use different addresses (OLED 0x3C, MPU6050 0x68).

## Upload

1. Set up Arduino IDE 2 with ESP32 support (see the [NetWatch upload steps](../NetWatch/README.md#upload)).
2. No extra libraries are needed: it only uses the built-in `Wire`.
3. Open `motion_sensor.ino` (in this folder). Select **Tools → Board → esp32 → ESP32 Dev Module** and your board's COM port.
4. Click **Upload**.
5. To check it works, open the Serial Monitor at **115200** baud. You should see `MPU6050 OK at 0x68`, then a stream of `pitch:…,roll:…` lines that change as you tilt the board.

## Tilt games

The [`games/`](games) folder has browser games you steer by tilting the board.

| Game | What you do |
|---|---|
| [sky-runner.html](games/sky-runner.html) | Fly a plane through a 3D city, grab rings, dodge buildings. |
| [tilt-flyer.html](games/tilt-flyer.html) | Tilt to fly through gaps between pillars. |
| [astro-tilt.html](games/astro-tilt.html) | Tilt a spaceship, shoot asteroids and saucers. |
| [tilt-maze.html](games/tilt-maze.html) | Tilt a wooden board to roll a ball to the goal. |

### How to play

1. Upload `motion_sensor.ino` and plug the board into your computer.
2. **Close the Arduino Serial Monitor.** Only one program can use the port at a time.
3. Download the game file and open it in **Chrome or Edge**. Other browsers don't support Web Serial.
4. Click **Connect ESP32** and pick the board's COM port.
5. Hold the board level, then press **Center** (or the **C** key).
6. Tilt to play.

No sensor? Every game also works with the keyboard: arrow keys or WASD.

Sky Runner needs an internet connection, because it loads its 3D engine from the web. The other three work offline.

## Troubleshooting

| Problem | Fix |
|---|---|
| `MPU6050 not found - check wiring` | Check the four wires. The I2C scan line shows what the ESP32 can see: `0x68` or `0x69` means the sensor is found. |
| Game says "Port busy" | Close the Serial Monitor, the Arduino IDE, and any other game tab. |
| Controls feel backwards | Use the **Invert** checkboxes in the game's settings panel. |
| Plane drifts when the board is level | Hold it level and press **Center** again. |

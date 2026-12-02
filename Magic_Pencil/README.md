# Magic Pencil

Draw in the air. Hold the button and wave the pencil: an ESP32 with an MPU6050 motion sensor tracks the movement and draws it live on a phone or laptop screen over Wi-Fi.

Part of the [Things That Think Workshop](../README.md).

![Magic Pencil wiring](docs/wiring.jpg)

## What it does

- The MPU6050's gyroscope measures how fast you turn the pencil. Turning left/right moves the pen left/right, and tilting up/down moves it up/down.
- **Button held:** the pen is down and draws a line.
- **Button released:** the pen lifts. The cursor still moves, but nothing is drawn.
- The ESP32 makes its own Wi-Fi hotspot and serves the drawing page, so you don't need internet or an app.
- The page has five colours, a pen-size slider, **Centre** (moves the cursor back to the middle) and **Clear**.

## Parts

- ACEBOTT ESP32 Max V1.0 (or any ESP32 dev board)
- MPU6050 module (GY-521)
- Push button
- Breadboard and jumper wires

## Wiring

| Part | Pin | ESP32 |
|---|---|---|
| MPU6050 | VCC | 3V3 |
| MPU6050 | GND | GND |
| MPU6050 | SCL | SCL (22) |
| MPU6050 | SDA | SDA (21) |
| Button | one leg | 25 |
| Button | diagonal leg | GND |

The button sits across the middle gap of the breadboard. Only two **diagonal** legs are wired. The MPU6050's XDA, XCL, AD0 and INT pins are not used.

## Upload

1. Set up Arduino IDE 2 with ESP32 support (see the [NetWatch upload steps](../NetWatch/README.md#upload)).
2. No extra libraries are needed.
3. Open `Magic_Pencil.ino` (in this folder). Select **Tools → Board → esp32 → ESP32 Dev Module** and your board's COM port.
4. Click **Upload**.

## How to use

1. **Keep the pencil still on the table for 2 seconds** after it powers up. It's measuring the sensor's resting values; if it moves, the cursor will drift.
2. On your phone or laptop, join the Wi-Fi network:
   - **Name:** `MagicPencil`
   - **Password:** `magic1234`

   Your device may say "no internet". Stay connected anyway.
3. Open a browser and go to **http://192.168.4.1**
4. Hold the button and draw.

Press **Centre** on the page if the cursor wanders off the edge.

## Settings

These are at the top of the sketch under `SETTINGS YOU CAN CHANGE`:

| Setting | What it does |
|---|---|
| `WIFI_NAME`, `WIFI_PASSWORD` | Hotspot name and password (password must be at least 8 characters). |
| `SPEED` | How far the pen moves per degree you turn it. Raise it for bigger strokes. |
| `INVERT_LEFT_RIGHT`, `INVERT_UP_DOWN` | Flip a direction if the pen moves the wrong way. |
| `AXIS_LEFT_RIGHT`, `AXIS_UP_DOWN` | Which sensor axis drives each direction (0 = X, 1 = Y, 2 = Z). Change these if the directions are swapped, for example if you mount the sensor differently. |
| `DEADZONE` | Ignores tiny wobbles so a still pencil doesn't draw. |

## Troubleshooting

| Problem | Fix |
|---|---|
| Serial Monitor says `MPU6050 NOT found` | Check the SDA, SCL, VCC and GND wires. |
| Cursor drifts on its own | Restart the board and keep it completely still for the first 2 seconds. |
| Pen moves the wrong way | Flip `INVERT_LEFT_RIGHT` or `INVERT_UP_DOWN`. |
| Left/right and up/down are swapped | Try different numbers for `AXIS_LEFT_RIGHT` and `AXIS_UP_DOWN`. |
| Button does nothing | Make sure the two wired legs are **diagonal** from each other. |
| Page shows "Reconnecting..." | Your device left the MagicPencil Wi-Fi. Rejoin it. |

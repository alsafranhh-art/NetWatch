# Things That Think Workshop

ESP32 projects that sense, measure and react. Each project has its own folder, with its code and a README explaining how to build and use it.

<img src="qr.png" alt="QR code linking to this repo" width="160" align="right">

Scan the QR code to open this repo on your phone.

## Projects

| Project | What it is |
|---|---|
| [NetWatch](NetWatch/README.md) | A handheld Wi-Fi scanner and network checker with an OLED screen, joystick and buzzer. |
| [Motion Sensor](motion_sensor/README.md) | Reads tilt from an MPU6050 sensor, plus four browser games you control by tilting the board. |

## Layout

```
NetWatch/          Wi-Fi scanner sketch, README, docs and screen pictures
motion_sensor/     MPU6050 tilt sketch, README and the tilt games
```

## What you need

- An ESP32 dev board
- [Arduino IDE 2](https://www.arduino.cc/en/software) with ESP32 support. The [NetWatch upload steps](NetWatch/README.md#upload) show how to set it up.

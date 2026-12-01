# Libraries

Every library `NetWatch.ino` uses, and where it comes from. The versions listed are the ones NetWatch was built and tested with.

## Install these (Library Manager)

In Arduino IDE: **Tools → Manage Libraries…**, search for each name, then click **Install**.

| Library | Version | Used for | Link |
|---|---|---|---|
| Adafruit SSD1306 | 2.5.17 | Drives the 0.96" OLED | [GitHub](https://github.com/adafruit/Adafruit_SSD1306) |
| Adafruit GFX Library | 2.0.0 | Text, shapes and bars on the OLED | [GitHub](https://github.com/adafruit/Adafruit-GFX-Library) |
| Adafruit BusIO | 1.17.4 | Needed by the two above (the IDE offers to install it for you) | [GitHub](https://github.com/adafruit/Adafruit_BusIO) |

Or from a terminal with arduino-cli:

```
arduino-cli lib install "Adafruit SSD1306" "Adafruit GFX Library" "Adafruit BusIO"
```

## Already included with the ESP32 board package

Nothing to install: these come with **esp32 by Espressif Systems** (built with version 4.0.0).

| Include | Used for |
|---|---|
| `WiFi.h` | Wi-Fi scan, hotspot and connecting |
| `Preferences.h` | Remembers the saved Wi-Fi after power-off |
| `WebServer.h` | The phone page |
| `DNSServer.h` | Opens the phone page by itself when a phone joins the hotspot |
| `ESPmDNS.h` | `http://netwatch.local` on your home Wi-Fi |
| `HTTPClient.h`, `WiFiClientSecure.h` | Download speed test |
| `Wire.h` | I2C connection to the OLED |
| `qrcode.h` | QR code on the OLED |
| `ping/ping_sock.h` | Ping to the router |
| `lwip/etharp.h`, `lwip/priv/tcpip_priv.h`, `esp_netif.h`, `esp_netif_net_stack.h` | IP Scanner (ARP scan) |

## Board

- **Board package:** esp32 by Espressif Systems, version 4.0.0
- **Board:** ESP32 Dev Module
- **Boards Manager URL:** `https://espressif.github.io/arduino-esp32/package_esp32_index.json`

# How to use NetWatch

A walkthrough of every screen: what it looks like, and what to do. The pictures are mockups of the 0.96" OLED.

## Controls

- **Joystick Up / Down** — move the highlight
- **Joystick Right / Left** — change channel, or go back
- **Press the joystick** — select
- **No joystick?** Use the Serial Monitor (115200 baud): type a letter and press Enter — `w` up, `s` down, `a` left/back, `d` right, `e` press.

---

## 1. Power-up

<img src="docs/screens/boot.svg" width="320" alt="Boot screen">

When you plug it in, the RGB LED flashes **red → green → blue → white** (a quick test that all three colours work), the buzzer beeps once, and it scans for Wi-Fi. It also starts its own hotspot called **NetWatch**. Then the menu appears.

If the joystick isn't centred at power-up, it shows a warning and ignores the joystick so the menu won't scroll by itself. Fix the wiring and press the **EN** button to restart.

---

## 2. The menu

The menu has two slides. **Up / Down** moves within a slide; **Right / Left** flips between them.

**Slide 1 — no Wi-Fi needed:**

<img src="docs/screens/menu1.svg" width="320" alt="Menu slide 1">

**Slide 2 — needs Wi-Fi:**

<img src="docs/screens/menu2.svg" width="320" alt="Menu slide 2">

Press the joystick to open the highlighted option.

---

## 3. Scan Wi-Fi

<img src="docs/screens/scan.svg" width="320" alt="Scan Wi-Fi list">

Lists nearby networks. Each row: name, security (WPA2, OPEN…), channel, and signal bars. A **`!`** in front means the network is unsafe (open or WEP).

- **Up / Down** — pick a network
- **Right / Left** — filter by channel (ALL, 1, 6, 11…)
- **Press** — connect to it. The screen then tells you to join the NetWatch hotspot on your phone and type the Wi-Fi password there.
- **Left at "ALL CH"** — back to the menu

---

## 4. Link Check

<img src="docs/screens/linkcheck.svg" width="320" alt="Link Check">

Opens after you connect from Scan Wi-Fi. It checks the connection every 30 seconds: signal strength, ping to the router (lag and packet loss), and download speed. The big word is the verdict — **GOOD**, **WEAK**, or **BAD** (with the reason). A bad connection turns the LED red and beeps.

- **Press** — scan the devices on this network (IP Scanner)
- **Right** — test again now
- **Left** — back

---

## 5. Signal Detector

<img src="docs/screens/signal.svg" width="320" alt="Signal Detector">

A hot/cold finder for a router. Pick a network, then walk around: the buzzer beeps faster and the bar fills as you get closer. The word changes **COLD → WARM → HOT → HERE!**

- **Left** — stop and go back

---

## 6. IP Scanner

<img src="docs/screens/ipscan.svg" width="320" alt="IP Scanner">

Lists every device on the Wi-Fi you joined. Each row shows the end of the device's IP (`.42` = 192.168.x.42) and what it is: **ROUTER**, a **phone/laptop** (random "private" MAC), or **other device** (TV, printer, speaker…). The bottom line is the highlighted device's MAC address.

- **Up / Down** — move the highlight
- **Press** — check that device's open ports
- **Right** — scan again
- **Left** — back

Only scan networks and devices you own or have permission to test.

---

## 7. Network Watch

<img src="docs/screens/watch.svg" width="320" alt="Network Watch">

Learns the devices normally on your Wi-Fi, then rescans every 30 seconds. If an **unknown** device joins, the LED turns red, the alert light comes on, and the buzzer sounds.

- **Press** — trust the current devices (add them to the known list)
- **Left** — stop watching

---

## 8. Device Monitor

<img src="docs/screens/devices.svg" width="320" alt="Device Monitor">

Counts the phones and laptops connected to the **NetWatch hotspot** (name and password shown at the top). At 4 or more, the LED turns red and it beeps.

- **Left** — back

---

## 9. Phone Page

<img src="docs/screens/phone.svg" width="320" alt="Phone Page QR">

Shows a QR code. Scan it with your phone camera — the phone joins the hotspot and the page opens by itself, with live status, speed history, the device list, and buttons. On your home Wi-Fi the same page is at `http://netwatch.local` or the IP shown.

- **Right / Press** — switch between the QR code and the text instructions
- **Left** — back

---

## LED colours

| Colour | Meaning |
|---|---|
| White | Idle |
| Green | Connected, all good |
| Blue | Busy (scanning or testing) |
| Purple | Waiting for your phone |
| Yellow | Weak Wi-Fi signal |
| Red | Warning: bad link, new device, or too many devices |

---

## If the screen stays blank

- Check the OLED wiring: VCC, GND, SDA → 21, SCL → 22.
- Some 0.96"/1.3" OLEDs use the SH1106 chip instead of SSD1306. If yours is blank but wired right, that may be why.
- Open the Serial Monitor at 115200 baud: NetWatch prints everything there too, so you can use it with no screen at all.

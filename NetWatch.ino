
#include <WiFi.h>
#include <Preferences.h>
#include <WebServer.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "ping/ping_sock.h"
#include "lwip/etharp.h"
#include "lwip/priv/tcpip_priv.h"
#include "esp_netif.h"
#include "esp_netif_net_stack.h"
#include <DNSServer.h>
#include <ESPmDNS.h>
#include "qrcode.h"  // QR code generator that ships with the ESP32 core

// ================= CUSTOMIZE HERE =================
const char* AP_NAME      = "NetWatch";  // hotspot name your phone connects to
const char* AP_PASS      = "detective123";  // at least 8 characters
const int   WARN_DEVICES = 4;               // LED turns red at this many hotspot devices

const char* WIFI_SSID    = "";              // empty = use the Wi-Fi saved from the phone page
const char* WIFI_PASS    = "";              // (or hard-code both here instead)
const int   WATCH_SECONDS = 30;             // Network Watch: seconds between scans

// Connection check: what counts as a BAD connection
const int   MONITOR_SECONDS = 30;   // seconds between tests
const int   WEAK_RSSI    = -70;     // signal weaker than this = yellow LED, one beep (dBm)
const int   BAD_RSSI     = -85;     // signal weaker than this = BAD, red LED (dBm)
const int   BAD_PING_MS  = 150;     // router answers slower than this (ms)
const int   BAD_LOSS_PCT = 20;      // more than this % of pings lost
const int   BAD_KBPS     = 1000;    // download slower than this (1000 kbps = 1 Mbps)
const char* SPEED_URL    = "https://speed.cloudflare.com/__down?bytes=300000";  // 300 KB test file

const bool  CONNECT_AT_BOOT = true;     // join the saved Wi-Fi at power-up (only if it is in range)
const char* MDNS_NAME    = "netwatch";  // phone page on your home Wi-Fi: http://netwatch.local

// Signal Detector: signal that counts as "far away" and "right next to it" (dBm)
const int   SIG_FAR  = -90;
const int   SIG_NEAR = -35;

// Port check: how long to wait for each port to answer (ms). Raise it on slow networks.
const int   PORT_TIMEOUT_MS = 300;
// ==================================================

// Pins - change these if you wire differently
#define OLED_SDA 21
#define OLED_SCL 22
#define OLED_ADDR 0x3C  // matches the "IIC ADDRESS SELECT" jumper on the back
#define JOY_X    32   // must be an ADC1 pin (32-39): ADC2 pins stop working when Wi-Fi is on
#define JOY_Y    33
#define JOY_SW   16
#define LED_R    25
#define LED_G    26
#define LED_B    27
#define BUZZER   17
#define ALERT_LIGHT 13  // optional extra light (LED or relay module): ON when a warning is active

// Set to true once the joystick is wired (unwired joystick pins give random readings)
const bool USE_JOYSTICK = true;

// Calibration knobs - tweak if things behave backwards
const bool LED_COMMON_ANODE = false;  // true if LED colours are inverted (common pin on 3V3)
const bool INVERT_Y         = false;  // true if Up/Down are swapped
const bool INVERT_X         = false;  // true if Left/Right are swapped
const int  JOY_LOW = 1000, JOY_HIGH = 3000;  // joystick dead zone (0..4095, centre ~1900)
const bool FLIP_SCREEN      = false;  // true if the OLED text is upside down
const int  ARP_WAIT_MS = 300;         // IP scan: wait per batch; raise if sleepy phones get missed

// I2C at 100 kHz (not 400): slower but survives loose/long OLED wires (the diagnose found a few dropped messages)
Adafruit_SSD1306 oled(128, 64, &Wire, -1, 100000, 100000);

enum Screen { MENU, SCAN, CONNECT, NETMON, IPSCAN, WATCH, DEVICES, SIGDET, PORTSCAN, PHONE };
enum Input  { NONE, UP, DOWN, LEFT, RIGHT, PRESS };

Screen screen = MENU;
Screen goal = NETMON;  // screen to open once a network is picked (and joined) in the scan list
int menuSel = 0;
const char* MENU_ITEMS[] = { "Scan Wi-Fi", "Signal Detector", "Device Monitor", "Phone Page",  // slide 1: no Wi-Fi needed
                             "IP Scanner", "Network Watch" };                                  // slide 2: needs Wi-Fi
const int MENU_COUNT = 6;
const int OFFLINE_COUNT = 4;  // how many options are on slide 1
WebServer server(80);
Preferences prefs;

struct Device { IPAddress ip; uint8_t mac[6]; };
const int MAX_FOUND = 64;
Device found[MAX_FOUND];
int foundCount = 0;

// ponytail: known devices live in RAM, so a reboot relearns them; save to Preferences if that matters
Device known[MAX_FOUND];
int knownCount = 0;
bool intruder = false;          // an unknown device is on the network
unsigned long lastWatch = 0;

// Wi-Fi scan list: view[] = indexes of the networks on the chosen channel
int netCount = 0;
int chans[14], chanCount = 0;   // channels that have networks
int chanIdx = 0;                // 0 = ALL, else chans[chanIdx - 1]
int view[MAX_FOUND], viewCount = 0;
int sel = 0, scrollTop = 0;
const int ROWS = 6;             // list rows that fit on the 128x64 screen
const int IP_ROWS = 5;          // IP list leaves the bottom line for the MAC address

String pendingSsid;             // network picked on the device, waiting for its password from the phone
bool wantConnect = false;       // phone page saved a password: connect from loop()

// Connection check results
int rssi = 0, pingMs = -1, lossPct = -1, kbps = -1;
const char* netWhy = nullptr;   // reason the connection is bad, nullptr = good
bool netBad = false, netWeak = false, testing = false;
unsigned long lastTest = 0;

int devices = 0;

// Live phone page
DNSServer dnsServer;
int hist[10], histCount = 0;            // last link-check speeds (kbps, -1 = failed), newest last
const char* lastVerdict = "NOT TESTED";
bool wantTest = false, wantIpScan = false, lightOn = false;
bool phoneText = false;                 // Phone Page / Connect screen: false = QR code, true = text

// Signal Detector
String sigSsid;
uint8_t sigBssid[6];
int sigChan = 1, sigMiss = 0;
float sigRssi = -100;
unsigned long lastSig = 0, lastBeep = 0;

// Port check: common "doors" into a device. risky = old or often attacked, better closed.
struct Port { uint16_t num; const char* name; bool risky; };
const Port PORT_LIST[] = {
  {21, "FTP files", true},  {22, "SSH login", false},  {23, "Telnet", true},
  {53, "DNS", false},        {80, "web page", false},   {139, "file share", true},
  {443, "secure web", false}, {445, "file share", true}, {554, "camera video", false},
  {3389, "remote desk", true}, {8080, "web (alt)", false}, {9100, "printer", false},
};
const int PORT_COUNT = sizeof(PORT_LIST) / sizeof(PORT_LIST[0]);
int openPorts[PORT_COUNT], openCount = 0;  // indexes into PORT_LIST
IPAddress portIp;

// ---------- outputs ----------
void setLed(int r, int g, int b) {
  if (LED_COMMON_ANODE) { r = 255 - r; g = 255 - g; b = 255 - b; }
  analogWrite(LED_R, r);
  analogWrite(LED_G, g);
  analogWrite(LED_B, b);
}

// LED colours: red = warning, yellow = weak signal, purple = waiting for your phone,
// green = connected and fine, white = idle, blue = busy (set while scanning/testing).
// Yellow is mixed from red + some green: lower the 110 if yours looks green, raise it if orange.
int sigPct() {  // Signal Detector: 0 = far away, 100 = right next to it
  return constrain((int)((sigRssi - SIG_FAR) * 100 / (SIG_NEAR - SIG_FAR)), 0, 100);
}

void updateLed() {
  bool online = WiFi.status() == WL_CONNECTED;
  bool warning = intruder || netBad || devices >= WARN_DEVICES;
  if (screen == SIGDET) {  // hot/cold: red far, yellow closer, green very close
    int p = sigPct();
    if (p < 34) setLed(255, 0, 0); else if (p < 67) setLed(255, 110, 0); else setLed(0, 255, 0);
  }
  else if (warning)                              setLed(255, 0, 0);
  else if (netWeak)                              setLed(255, 110, 0);
  else if (screen == CONNECT)                    setLed(160, 0, 255);
  else if (online || screen == DEVICES)          setLed(0, 255, 0);
  else                                           setLed(255, 255, 255);
  digitalWrite(ALERT_LIGHT, (warning || lightOn) ? HIGH : LOW);  // lightOn = switched on from the phone page
}

void ledTest() {  // at power-up: red, green, blue, white. Anything missing or wrong = check that LED leg
  const int c[4][3] = {{255, 0, 0}, {0, 255, 0}, {0, 0, 255}, {255, 255, 255}};
  for (auto& k : c) { setLed(k[0], k[1], k[2]); delay(500); }
}

void beep(int ms) {
  digitalWrite(BUZZER, HIGH);
  delay(ms);
  digitalWrite(BUZZER, LOW);
}

// ---------- joystick (faulty-part tolerant) ----------
// A broken, unplugged or unpowered axis sits off-centre forever (e.g. Y ~0 = "Up" held = menu
// scrolls up by itself). Any axis that stays off-centre longer than STUCK_MS is ignored until it
// reads centre again. If an axis is dead, the button does everything:
//   tap = Down (next item)    hold 0.6 s = Select    hold 2 s = Back
// ponytail: holding a direction over 3 s also counts as "stuck"; raise STUCK_MS if you scroll long lists that way
const unsigned long STUCK_MS = 3000;
bool xDead = false, yDead = false;
unsigned long xOffSince = 0, yOffSince = 0;

bool axisUsable(int v, unsigned long& offSince, bool& dead, const char* name) {
  if (v >= JOY_LOW && v <= JOY_HIGH) {  // centred = healthy again
    offSince = 0;
    if (dead) { dead = false; Serial.printf("Joystick %s works again\n", name); }
    return true;
  }
  if (!offSince) offSince = millis();
  if (!dead && millis() - offSince > STUCK_MS) {
    dead = true;
    Serial.printf("Joystick %s stuck at %d: ignoring it. Button: tap=down, hold=select, long hold=back\n", name, v);
  }
  return !dead;
}

void checkJoystick() {  // at power-up the stick must rest in the centre, else that axis is dead right away
  if (!USE_JOYSTICK) return;
  long xs = 0, ys = 0;
  for (int i = 0; i < 20; i++) { xs += analogRead(JOY_X); ys += analogRead(JOY_Y); delay(5); }
  int x = xs / 20, y = ys / 20;
  xDead = x < JOY_LOW || x > JOY_HIGH;
  yDead = y < JOY_LOW || y > JOY_HIGH;
  Serial.printf("Joystick at rest: X %d%s  Y %d%s  (centre ~1900)\n", x, xDead ? " DEAD" : "", y, yDead ? " DEAD" : "");
  if (xDead || yDead) {
    header("JOYSTICK FAULT");
    oled.setCursor(0, 12); oled.printf("X %4d %s", x, xDead ? "dead" : "ok");
    oled.setCursor(0, 21); oled.printf("Y %4d %s", y, yDead ? "dead" : "ok");
    oled.setCursor(0, 33); oled.print("Button mode:");
    oled.setCursor(0, 42); oled.print("tap=down hold=select");
    oled.setCursor(0, 51); oled.print("long hold (2s)=back");
    oled.display();
    delay(3000);
  }
}

Input readJoystick() {
  static unsigned long lastMove = 0, lastSw = 0, downAt = 0;
  static bool wasPressed = false, backFired = false;

  // Keyboard control from the Serial Monitor
  while (Serial.available()) {
    switch (tolower(Serial.read())) {
      case 'w': return UP;
      case 's': return DOWN;
      case 'a': return LEFT;
      case 'd': return RIGHT;
      case 'e': return PRESS;
    }
  }
  if (!USE_JOYSTICK) return NONE;

  bool buttonMode = xDead || yDead;
  bool pressed = digitalRead(JOY_SW) == LOW;
  if (pressed != wasPressed && millis() - lastSw > 50) {  // 50 ms debounce
    wasPressed = pressed;
    lastSw = millis();
    if (!buttonMode) { if (pressed) return PRESS; }
    else if (pressed) { downAt = millis(); backFired = false; }
    else if (!backFired) return millis() - downAt < 600 ? DOWN : PRESS;  // released: tap or hold
  }
  if (buttonMode && wasPressed && !backFired && millis() - downAt > 2000) { backFired = true; return LEFT; }

  if (millis() - lastMove < 250) return NONE;  // repeat speed when held
  int x = analogRead(JOY_X), y = analogRead(JOY_Y);
  if (INVERT_X) x = 4095 - x;
  if (INVERT_Y) y = 4095 - y;
  bool xOk = axisUsable(x, xOffSince, xDead, "X");
  bool yOk = axisUsable(y, yOffSince, yDead, "Y");

  Input in = NONE;
  if      (yOk && y < JOY_LOW)  in = UP;
  else if (yOk && y > JOY_HIGH) in = DOWN;
  else if (xOk && x < JOY_LOW)  in = LEFT;
  else if (xOk && x > JOY_HIGH) in = RIGHT;
  if (in != NONE) lastMove = millis();
  return in;
}

// ---------- Wi-Fi helpers ----------
const char* securityName(wifi_auth_mode_t m) {  // max 4 letters so it fits on the OLED
  switch (m) {
    case WIFI_AUTH_OPEN:            return "OPEN";
    case WIFI_AUTH_WEP:             return "WEP";
    case WIFI_AUTH_WPA_PSK:         return "WPA";
    case WIFI_AUTH_WPA2_PSK:        return "WPA2";
    case WIFI_AUTH_WPA_WPA2_PSK:    return "WP12";
    case WIFI_AUTH_WPA2_ENTERPRISE: return "ENT";
    case WIFI_AUTH_WPA3_PSK:        return "WPA3";
    case WIFI_AUTH_WPA2_WPA3_PSK:   return "WP23";
    default:                        return "?";
  }
}

bool isUnsafe(wifi_auth_mode_t m) {
  return m == WIFI_AUTH_OPEN || m == WIFI_AUTH_WEP;
}

int signalBars(int rssi) {
  if (rssi > -55) return 4;
  if (rssi > -65) return 3;
  if (rssi > -75) return 2;
  if (rssi > -85) return 1;
  return 0;
}

// ---------- IP scan (ARP) helpers ----------
// Every device on a network must answer ARP ("who has this IP?"), even if it blocks ping.
// lwIP must be called from its own thread, so each step goes through tcpip_api_call.
struct ArpCall {
  struct tcpip_api_call_data base;
  struct netif* nif;
  ip4_addr_t ip;
  bool ok;
  uint8_t mac[6];
};

static err_t arpRequest(struct tcpip_api_call_data* d) {
  ArpCall* c = (ArpCall*)d;
  etharp_request(c->nif, &c->ip);
  return ERR_OK;
}

static err_t arpLookup(struct tcpip_api_call_data* d) {
  ArpCall* c = (ArpCall*)d;
  struct eth_addr* mac;
  const ip4_addr_t* ipRet;
  c->ok = etharp_find_addr(c->nif, &c->ip, &mac, &ipRet) >= 0;
  if (c->ok) memcpy(c->mac, mac->addr, 6);
  return ERR_OK;
}

void macToStr(const uint8_t* m, char* out) {
  sprintf(out, "%02X:%02X:%02X:%02X:%02X:%02X", m[0], m[1], m[2], m[3], m[4], m[5]);
}

bool isPrivateMac(const uint8_t* m) { return m[0] & 0x02; }  // random MAC = phone/laptop privacy mode

// ---------- drawing (128x64 OLED, text size 1 = 21 chars x 8 lines) ----------
void header(const char* text) {  // clears the screen and draws a white title bar
  oled.clearDisplay();
  oled.fillRect(0, 0, 128, 9, SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setTextColor(SSD1306_BLACK);
  oled.setCursor(2, 1);
  oled.print(text);
  oled.setTextColor(SSD1306_WHITE);
}

void status(const char* text) {  // one-line message while something slow runs
  header(text);
  oled.display();
}

void drawBars(int x, int y, int n, uint16_t c = SSD1306_WHITE) {
  for (int i = 0; i < 4; i++) {
    int h = 2 + i * 2;
    if (i < n) oled.fillRect(x + i * 4, y + 8 - h, 3, h, c);
    else oled.drawFastHLine(x + i * 4, y + 7, 3, c);
  }
}

void drawMenu() {
  bool online = menuSel >= OFFLINE_COUNT;
  int first = online ? OFFLINE_COUNT : 0, last = online ? MENU_COUNT : OFFLINE_COUNT;
  header(online ? "< NEEDS WI-FI     2/2" : "NO WI-FI NEEDED > 1/2");
  for (int i = first; i < last; i++) {
    int y = 13 + (i - first) * 12;
    bool sel = i == menuSel;
    if (sel) oled.fillRect(0, y - 2, 128, 11, SSD1306_WHITE);
    oled.setTextColor(sel ? SSD1306_BLACK : SSD1306_WHITE);
    oled.setCursor(4, y);
    oled.print(sel ? "> " : "  ");
    oled.print(MENU_ITEMS[i]);
  }
  oled.display();

  Serial.println("\n===== NETWATCH =====");
  for (int i = 0; i < MENU_COUNT; i++)
    Serial.printf(" %s %s\n", i == menuSel ? ">" : " ", MENU_ITEMS[i]);
  Serial.println("w/s = move   d/a = other slide   e = select");
}

void buildView() {  // networks on the chosen channel
  int ch = chanIdx ? chans[chanIdx - 1] : 0;
  viewCount = 0;
  for (int i = 0; i < netCount && viewCount < MAX_FOUND; i++)
    if (!ch || WiFi.channel(i) == ch) view[viewCount++] = i;
  sel = scrollTop = 0;
}

// ponytail: full-screen redraw on every move, slight flicker; redraw only changed rows if it bothers you
void drawScan() {
  char title[24];
  if (chanIdx) snprintf(title, sizeof title, "< CH %d   %d nets >", chans[chanIdx - 1], viewCount);
  else         snprintf(title, sizeof title, "< ALL CH  %d nets >", viewCount);
  header(title);

  for (int r = 0; r < ROWS && scrollTop + r < viewCount; r++) {
    int i = view[scrollTop + r];
    int y = 11 + r * 9;
    bool hi = scrollTop + r == sel;
    uint16_t c = hi ? SSD1306_BLACK : SSD1306_WHITE;
    if (hi) oled.fillRect(0, y - 1, 128, 9, SSD1306_WHITE);
    oled.setTextColor(c);

    wifi_auth_mode_t m = WiFi.encryptionType(i);
    String ssid = WiFi.SSID(i);
    if (ssid.length() == 0) ssid = "(hidden)";
    oled.setCursor(0, y);
    oled.print(isUnsafe(m) ? "!" : " ");
    oled.print(ssid.substring(0, 10));
    oled.setCursor(68, y);  oled.print(securityName(m));
    oled.setCursor(94, y);  oled.print(WiFi.channel(i));
    drawBars(112, y, signalBars(WiFi.RSSI(i)), c);
  }
  if (viewCount == 0) { oled.setCursor(0, 20); oled.print("No networks. Press"); oled.setCursor(0, 29); oled.print("to scan again."); }
  oled.setTextColor(SSD1306_WHITE);
  oled.display();

  Serial.println(title);
  if (viewCount) Serial.printf("  > %s  (ch %d, %s, %d dBm)\n", WiFi.SSID(view[sel]).c_str(),
                               WiFi.channel(view[sel]), securityName(WiFi.encryptionType(view[sel])), WiFi.RSSI(view[sel]));
  Serial.println(goal == SIGDET ? "w/s = pick   d/a = channel   e = track this network   a at ALL = menu"
                                : "w/s = pick   d/a = channel   e = connect   a at ALL = menu");
}

// ---------- QR code: phone camera joins the hotspot without typing ----------
bool qrFits = false;

static void drawQr(esp_qrcode_handle_t q) {  // white 64x64 square on the left, 2 px per QR dot
  int n = esp_qrcode_get_size(q);
  qrFits = n * 2 + 4 <= 64;
  if (!qrFits) return;
  int off = (64 - n * 2) / 2;
  oled.fillRect(0, 0, 64, 64, SSD1306_WHITE);
  for (int y = 0; y < n; y++)
    for (int x = 0; x < n; x++)
      if (esp_qrcode_get_module(q, x, y)) oled.fillRect(off + x * 2, off + y * 2, 2, 2, SSD1306_BLACK);
}

// ponytail: AP_NAME/AP_PASS go into the QR as-is; escape ; , : \ " if you put those characters in them
bool drawWifiQr() {  // false = too long to fit at 2 px per dot: caller shows text instead
  char txt[100];
  snprintf(txt, sizeof txt, "WIFI:S:%s;T:WPA;P:%s;;", AP_NAME, AP_PASS);
  esp_qrcode_config_t cfg = {};
  cfg.display_func = drawQr;
  cfg.max_qrcode_version = 4;
  cfg.qrcode_ecc_level = ESP_QRCODE_ECC_LOW;
  qrFits = false;
  esp_qrcode_generate(&cfg, txt);
  return qrFits;
}

void drawConnect() {
  oled.clearDisplay();
  if (!phoneText && drawWifiQr()) {
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(68, 2);  oled.print("CONNECT");
    oled.setCursor(68, 12); oled.print((pendingSsid.length() ? pendingSsid : String("(hidden)")).substring(0, 10));
    oled.setCursor(68, 26); oled.print("Scan me");
    oled.setCursor(68, 35); oled.print("with phone");
    oled.setCursor(68, 44); oled.print("camera,");
    oled.setCursor(68, 53); oled.print("type pw");
  } else {
    header("CONNECT");
    oled.setCursor(0, 11); oled.print(pendingSsid.length() ? pendingSsid.substring(0, 21) : String("(hidden network)"));
    oled.setCursor(0, 20); oled.print("Phone: join Wi-Fi");
    oled.setCursor(0, 29); oled.print(AP_NAME);
    oled.setCursor(0, 38); oled.print("pw "); oled.print(AP_PASS);
    oled.setCursor(0, 47); oled.print("open 192.168.4.1");
    oled.setCursor(0, 56); oled.print("type pw  > = QR");
  }
  oled.display();

  Serial.printf("\n===== CONNECT to %s =====\n", pendingSsid.c_str());
  Serial.printf("Phone: scan the QR code, or join '%s' (password %s). The page opens by itself\n"
                "(or open http://192.168.4.1). Type the Wi-Fi password there.   d = QR/text   a = back\n", AP_NAME, AP_PASS);
}

void drawPhone() {
  oled.clearDisplay();
  if (!phoneText && drawWifiQr()) {
    oled.setTextColor(SSD1306_WHITE);
    oled.setCursor(68, 2);  oled.print("SCAN ME");
    oled.setCursor(68, 16); oled.print("Phone");
    oled.setCursor(68, 25); oled.print("camera:");
    oled.setCursor(68, 34); oled.print("joins and");
    oled.setCursor(68, 43); oled.print("opens page");
    oled.setCursor(68, 56); oled.print("> = text");
  } else {
    header("PHONE PAGE");
    oled.setCursor(0, 11); oled.print("Join "); oled.print(AP_NAME);
    oled.setCursor(0, 20); oled.print("pw "); oled.print(AP_PASS);
    oled.setCursor(0, 29); oled.print("open 192.168.4.1");
    oled.setCursor(0, 38); oled.print("Home Wi-Fi: open");
    oled.setCursor(0, 47); oled.print(MDNS_NAME); oled.print(".local");
    oled.setCursor(0, 56);
    if (WiFi.status() == WL_CONNECTED) oled.print(WiFi.localIP());
    else oled.print("(not connected)");
  }
  oled.display();

  Serial.println("\n===== PHONE PAGE =====");
  Serial.printf("Hotspot: scan the QR or join '%s' (password %s): the page opens by itself, or open http://192.168.4.1\n",
                AP_NAME, AP_PASS);
  if (WiFi.status() == WL_CONNECTED)
    Serial.printf("On your home Wi-Fi: http://%s.local  or  http://%s\n", MDNS_NAME, WiFi.localIP().toString().c_str());
  Serial.println("d = QR / text   a = back");
}

void drawSignal() {
  header("SIGNAL DETECTOR");
  oled.setCursor(0, 11); oled.print(sigSsid.substring(0, 21));
  int p = sigPct();
  const char* word = sigMiss >= 3 ? "LOST" : p >= 85 ? "HERE!" : p >= 60 ? "HOT" : p >= 30 ? "WARM" : "COLD";
  oled.setTextSize(2);
  oled.setCursor(0, 22); oled.printf("%d dBm", (int)sigRssi);
  oled.setCursor(0, 40); oled.print(word);
  oled.setTextSize(1);
  oled.setCursor(92, 44); oled.printf("ch %d", sigChan);
  oled.drawRect(0, 57, 128, 7, SSD1306_WHITE);           // how close: empty = far, full = here
  oled.fillRect(0, 57, 128 * p / 100, 7, SSD1306_WHITE);
  oled.display();
}

void drawPorts() {
  char t[24];
  snprintf(t, sizeof t, ".%d: %d open port%s", portIp[3], openCount, openCount == 1 ? "" : "s");
  header(t);
  if (openCount == 0) {
    oled.setCursor(0, 20); oled.print("No open ports found");
    oled.setCursor(0, 32); oled.print("Good: fewer ways in");
  }
  for (int r = 0; r < openCount && r < 5; r++) {
    const Port& p = PORT_LIST[openPorts[r]];
    oled.setCursor(0, 11 + r * 9);
    oled.printf("%c%-5u %s", p.risky ? '!' : ' ', p.num, p.name);
  }
  oled.setCursor(0, 56);
  if (openCount > 5) oled.printf("+%d more (Serial)", openCount - 5);
  else oled.print("!=risky   left=back");
  oled.display();
}

void drawNetmon() {
  header(testing ? "LINK: testing..." : "LINK CHECK");
  bool online = WiFi.status() == WL_CONNECTED;
  oled.setCursor(0, 11); oled.print(online ? WiFi.SSID().substring(0, 21) : String("(offline)"));
  oled.setCursor(0, 20); oled.printf("Signal %d dBm", rssi);
  drawBars(112, 20, signalBars(rssi));
  oled.setCursor(0, 29);
  if (pingMs < 0) oled.print("Ping --");
  else oled.printf("Ping %dms loss %d%%", pingMs, lossPct);
  oled.setCursor(0, 38); oled.print("Speed ");
  if (kbps < 0)          oled.print("--");
  else if (kbps >= 1000) oled.printf("%.1f Mbps", kbps / 1000.0);
  else                   oled.printf("%d kbps", kbps);
  if (!testing) {
    oled.setTextSize(2);
    oled.setCursor(0, 48);
    oled.print(netBad ? "BAD" : netWeak ? "WEAK" : "GOOD");
    oled.setTextSize(1);
    oled.setCursor(netBad ? 42 : 54, 52);
    oled.print(netBad ? netWhy : netWeak ? "low signal" : "press=IPs");
  }
  oled.display();
}

void drawDevices() {
  header("DEVICE MONITOR");
  oled.setCursor(0, 12); oled.print("AP: "); oled.print(AP_NAME);
  oled.setCursor(0, 21); oled.print("PW: "); oled.print(AP_PASS);

  bool warn = devices >= WARN_DEVICES;
  oled.setTextSize(3);
  oled.setCursor(4, 36);
  oled.print(devices);
  oled.setTextSize(1);
  oled.setCursor(50, 38); oled.print("connected");
  oled.setCursor(50, 50); oled.print(warn ? "TOO MANY!" : "ok");
  oled.display();

  Serial.println("\n===== DEVICE MONITOR =====");
  Serial.printf("Hotspot: %s   Password: %s\n", AP_NAME, AP_PASS);
  Serial.printf("Devices connected: %d%s\n", devices, warn ? "   <-- TOO MANY!" : "");
  Serial.println("a = back to menu");
}

// What kind of device is it? A phone/laptop uses a random "private" MAC; fixed-MAC devices are
// things like TVs, printers, speakers, cameras. Needs only the IP and MAC, no guessing from vendor tables.
const char* deviceKind(const Device& d) {
  if (d.ip == WiFi.gatewayIP()) return "ROUTER";
  if (d.ip == WiFi.localIP())   return "ME (this ESP32)";
  return isPrivateMac(d.mac) ? "phone/laptop" : "other device";
}

void drawIpScan() {
  char title[24];
  snprintf(title, sizeof title, "%d found on this Wi-Fi", foundCount);
  header(title);

  for (int r = 0; r < IP_ROWS && scrollTop + r < foundCount; r++) {
    Device& d = found[scrollTop + r];
    int y = 11 + r * 9;
    bool hi = scrollTop + r == sel;
    if (hi) oled.fillRect(0, y - 1, 128, 9, SSD1306_WHITE);
    oled.setTextColor(hi ? SSD1306_BLACK : SSD1306_WHITE);
    oled.setCursor(2, y);
    oled.printf(".%-3d %s", d.ip[3], deviceKind(d));
  }
  oled.setTextColor(SSD1306_WHITE);
  oled.drawFastHLine(0, 55, 128, SSD1306_WHITE);  // divider: the line below belongs to the highlighted row
  oled.setCursor(0, 57);
  if (foundCount) {  // "MAC" + hardware address of the highlighted device (exactly 21 characters)
    char mac[18];
    macToStr(found[sel].mac, mac);
    oled.print("MAC ");
    oled.print(mac);
  } else {
    oled.print("Nothing found");
  }
  oled.display();
  Serial.println("w/s = pick   e = check open ports   d = rescan   a = back to menu");
}

// ---------- joining a network ----------
// Wi-Fi details: hard-coded at the top, or saved from the phone page
void loadWifi(String& ssid, String& pass) {
  if (strlen(WIFI_SSID)) { ssid = WIFI_SSID; pass = WIFI_PASS; return; }
  prefs.begin("netdet", true);
  ssid = prefs.getString("ssid", "");
  pass = prefs.getString("pass", "");
  prefs.end();
}

void saveWifi(const String& ssid, const String& pass) {
  prefs.begin("netdet", false);
  prefs.putString("ssid", ssid);
  prefs.putString("pass", pass);
  prefs.end();
}

bool connectTo(const String& ssid, const String& pass) {
  if (WiFi.status() == WL_CONNECTED && WiFi.SSID() == ssid) return true;
  WiFi.disconnect();
  status("Connecting...");
  Serial.printf("Connecting to %s", ssid.c_str());
  WiFi.begin(ssid.c_str(), pass.c_str());
  for (int i = 0; i < 20 && WiFi.status() != WL_CONNECTED; i++) { delay(500); Serial.print("."); }
  Serial.println();

  if (WiFi.status() != WL_CONNECTED) {
    WiFi.disconnect();
    Serial.printf("Could not connect to %s - out of range, or wrong password?\n", ssid.c_str());
    status("Failed: wrong pw?");
    delay(1500);
    return false;
  }
  Serial.printf("Connected. My IP: %s\n", WiFi.localIP().toString().c_str());
  return true;
}

bool connectWifi() {  // join the saved network
  if (WiFi.status() == WL_CONNECTED) return true;
  String ssid, pass;
  loadWifi(ssid, pass);
  if (ssid.length() == 0) {
    Serial.println("\nNo Wi-Fi saved: pick a network in Scan Wi-Fi.");
    return false;
  }
  return connectTo(ssid, pass);
}

void openScreen(Screen s);

void startConnect(int i) {  // Press on a network in the scan list
  String ssid = WiFi.SSID(i);
  wifi_auth_mode_t m = WiFi.encryptionType(i);
  if (m == WIFI_AUTH_WPA2_ENTERPRISE) {  // needs a username too (school/work Wi-Fi)
    status("Enterprise: no");
    delay(1500);
    drawScan();
    return;
  }

  String saved, savedPass;
  loadWifi(saved, savedPass);
  if (m == WIFI_AUTH_OPEN) {  // no password needed
    status("OPEN = not encrypted!");
    beep(150);
    delay(1200);
    saveWifi(ssid, "");
    if (connectTo(ssid, "")) { openScreen(goal); return; }
  } else if (ssid.length() && ssid == saved) {  // password already saved
    if (connectTo(ssid, savedPass)) { openScreen(goal); return; }
  }

  pendingSsid = ssid;  // ask the phone for the password
  screen = CONNECT;
  drawConnect();
}

// ---------- phone page (http://192.168.4.1 on the NetWatch hotspot) ----------
String esc(const String& s) {  // SSIDs are attacker-controlled text: escape before putting in HTML
  String o;
  for (char c : s) {
    switch (c) {
      case '&':  o += "&amp;";  break;
      case '<':  o += "&lt;";   break;
      case '>':  o += "&gt;";   break;
      case '"':  o += "&quot;"; break;
      case '\'': o += "&#39;";  break;
      default:   o += c;
    }
  }
  return o;
}

// Phone page look: black grid, signal red, cut corners. System fonts only: the phone has no internet on the hotspot.
// To re-theme, change the red #e3211a and the background #070709 below.
const char CSS[] = R"css(
*{box-sizing:border-box}
body{margin:0;min-height:100vh;background:#070709;color:#f1ece4;font:15px/1.5 'Courier New',monospace;
background-image:linear-gradient(#ffffff0a 1px,transparent 1px),linear-gradient(90deg,#ffffff0a 1px,transparent 1px);background-size:32px 32px}
.card{position:relative;max-width:440px;margin:14px auto;padding:22px 20px 22px 32px;border:1px solid #e3211a;background:#0a0a0cf2;
clip-path:polygon(0 0,100% 0,100% calc(100% - 24px),calc(100% - 24px) 100%,0 100%)}
.card:before{content:'';position:absolute;left:0;top:0;bottom:0;width:10px;background:#e3211a}
.card:after{content:'';position:absolute;top:10px;right:10px;width:18px;height:18px;border:2px solid #e3211a;border-left:0;border-bottom:0}
h1{margin:4px 0 0;color:#e3211a;font-size:27px;letter-spacing:5px;text-transform:uppercase;text-shadow:0 0 14px #e3211a99}
.tag,.k,label{display:block;color:#e3211a;font-size:11px;letter-spacing:3px;text-transform:uppercase}
.sub{color:#8a8a8a;font-size:12px;letter-spacing:2px}
hr{border:0;border-top:1px solid #2a2a2e;margin:16px 0}
label{margin:14px 0 4px}
select,input{width:100%;padding:11px;background:#050506;color:#f1ece4;border:1px solid #4a1613;border-radius:0;font:inherit}
select:focus,input:focus{outline:0;border-color:#e3211a;box-shadow:0 0 10px #e3211a66}
button{width:100%;margin-top:16px;padding:13px;border:0;background:#e3211a;color:#070709;font:700 14px 'Courier New',monospace;
letter-spacing:4px;text-transform:uppercase;clip-path:polygon(0 0,100% 0,100% 65%,calc(100% - 14px) 100%,0 100%)}
button.ghost{background:transparent;color:#e3211a;border:1px solid #4a1613;clip-path:none}
.want{margin:4px 0 8px;padding:14px;border:1px solid #e3211a;background:#16090a;text-align:center;box-shadow:inset 4px 0 #e3211a}
.want b{display:block;color:#fff;font-size:22px;word-break:break-all;text-shadow:0 0 12px #e3211a99}
a{color:#e3211a}
.foot{margin-top:18px;color:#8a8a8a;font-size:11px;letter-spacing:2px;text-align:center}
.t{width:100%;border-collapse:collapse;font-size:14px}.t td{padding:7px 2px;border-bottom:1px solid #2a2a2e}
.t td:last-child{text-align:right}small{color:#8a8a8a}.new{color:#e3211a;font-weight:700}
.h{display:flex;align-items:flex-end;gap:4px;height:64px;margin:6px 0 4px}.h i{flex:1;background:#e3211a}
.row{display:flex;gap:10px}.row form{flex:1}
)css";

String page(const String& body, const char* sub = "Connect the device to a network") {
  return String("<!doctype html><meta name=viewport content='width=device-width,initial-scale=1'>"
                "<title>NetWatch</title><style>") + CSS +
         "</style><div class=card><span class=tag>Wi-Fi link // student access</span>"
         "<h1>NetWatch</h1><div class=sub>" + sub + "</div><hr>" + body +
         "<div class=foot>NETWATCH // ESP32</div></div>";
}

// Once the device is on your home Wi-Fi, everyone on it can open this page.
// Changing the device's Wi-Fi is only allowed from the NetWatch hotspot itself.
bool fromHotspot() { return server.client().localIP() == WiFi.softAPIP(); }

void denyNotHotspot() {
  server.send(403, "text/html", page("<div class=want><span class=k>Hotspot only</span><b>Join NetWatch</b></div>"
                                     "<p>Wi-Fi settings can only be changed from the NetWatch hotspot.</p>"
                                     "<a href=/>&lt; Back</a>"));
}

String kbpsText(int k) {
  if (k < 0) return "--";
  if (k >= 1000) return String(k / 1000.0, 1) + " Mbps";
  return String(k) + " kbps";
}

// Live status page: refreshes itself every 6 s
void handleDash() {
  bool online = WiFi.status() == WL_CONNECTED;
  String f = "<meta http-equiv=refresh content=6><div class=want><span class=k>";
  f += online ? esc(WiFi.SSID()) + " // " + WiFi.localIP().toString() : String("not on a Wi-Fi yet");
  f += String("</span><b>") + lastVerdict + "</b>";
  if (netWhy && strcmp(lastVerdict, "BAD") == 0) f += netWhy;
  f += "</div><table class=t>";
  f += "<tr><td>Signal<td>" + (rssi ? String(rssi) + " dBm" : String("--"));
  f += "<tr><td>Ping to router<td>" + (pingMs < 0 ? String("--") : String(pingMs) + " ms, " + lossPct + "% lost");
  f += "<tr><td>Speed<td>" + kbpsText(kbps);
  f += "<tr><td>On the hotspot<td>" + String(devices) + (devices == 1 ? " device" : " devices");
  f += String("<tr><td>Alert light<td>") + (lightOn ? "ON" : "off");
  f += "</table>";

  if (histCount) {  // speed of the last checks as bars, newest on the right
    int mx = 1;
    for (int i = 10 - histCount; i < 10; i++) mx = max(mx, hist[i]);
    f += "<label>Speed, last " + String(histCount) + " checks</label><div class=h>";
    for (int i = 10 - histCount; i < 10; i++)
      f += "<i style='height:" + String(hist[i] > 0 ? max(4, hist[i] * 100 / mx) : 2) + "%' title='" + kbpsText(hist[i]) + "'></i>";
    f += "</div>";
  }

  f += "<label>Devices on this Wi-Fi: " + String(foundCount) + " (last IP scan)</label><table class=t>";
  for (int i = 0; i < foundCount; i++) {
    char mac[18];
    macToStr(found[i].mac, mac);
    bool isNew = knownCount && !isKnown(found[i].mac);
    f += "<tr><td>" + found[i].ip.toString() + "<br><small>" + mac + "</small><td>" +
         (isNew ? "<span class=new>NEW </span>" : "") + deviceKind(found[i]);
  }
  if (foundCount == 0) f += "<tr><td>None yet: press Scan devices";
  f += "</table>"
       "<div class=row>"
       "<form method=post action=/do><input type=hidden name=a value=test><button>Test link</button></form>"
       "<form method=post action=/do><input type=hidden name=a value=scan><button>Scan devices</button></form></div>"
       "<form method=post action=/do><input type=hidden name=a value=light><button class=ghost>Turn light " +
       String(lightOn ? "off" : "on") + "</button></form>"
       "<div class=foot><a href=/wifi>Wi-Fi settings</a> // updates every 6 s<br>"
       "Tip: browser menu &gt; Add to Home screen</div>";
  server.send(200, "text/html", page(f, "Live status"));
}

// Buttons only leave a note; loop() does the slow work so the page answers right away
void handleDo() {
  String a = server.arg("a");
  if (a == "test") wantTest = true;
  else if (a == "scan") wantIpScan = true;
  else if (a == "light") { lightOn = !lightOn; updateLed(); }
  server.sendHeader("Location", "/");
  server.send(303, "text/plain", "");
}

// Phones test "is there internet?" by opening a web address. On the hotspot every name leads here
// (dnsServer), so this answer makes the phone pop up our page by itself, like hotel Wi-Fi.
void handleNotFound() {
  server.sendHeader("Location", "http://" + server.client().localIP().toString() + "/");
  server.send(302, "text/plain", "");
}

void handleRoot() {  // while the device waits for a password, the first page is the password form
  if (screen == CONNECT || (screen == PHONE && WiFi.status() != WL_CONNECTED)) handleWifi(); else handleDash();
}

void handleWifi() {
  if (!fromHotspot()) { denyNotHotspot(); return; }
  String ssid, pass;
  loadWifi(ssid, pass);
  String f;
  if (screen == CONNECT)
    f += "<div class=want><span class=k>Device wants</span><b>" +
         (pendingSsid.length() ? esc(pendingSsid) : String("hidden network: type its name below")) + "</b></div>";
  f += "<form method=post action=/save><label>Network</label><select name=ssid>";
  for (int i = 0; i < netCount; i++) {
    String s = WiFi.SSID(i);
    if (s.length()) f += String("<option") + (s == pendingSsid ? " selected>" : ">") + esc(s) + "</option>";
  }
  f += "</select><label>or type a name</label><input name=other autocapitalize=off>"
       "<label>Password</label><input name=pass type=password>"
       "<button>Connect</button></form>"
       "<form method=post action=/forget><button class=ghost>Forget saved Wi-Fi</button></form>"
       "<div class=foot>Saved: " + (ssid.length() ? esc(ssid) : String("none")) + "<br>"
       "List out of date? Open Scan Wi-Fi on the device, then reload.<br><a href=/>Live status</a></div>";
  server.send(200, "text/html", page(f));
}

void handleSave() {
  if (!fromHotspot()) { denyNotHotspot(); return; }
  String ssid = server.arg("other");
  ssid.trim();
  if (ssid.length() == 0) ssid = server.arg("ssid");
  String pass = server.arg("pass");
  if (ssid.length() == 0 || ssid.length() > 32 || pass.length() > 63 ||
      (pass.length() > 0 && pass.length() < 8)) {
    server.send(400, "text/html", page("<div class=want><span class=k>Not saved</span>"
                                      "<b>Check the password</b></div><p>It must be 8-63 characters "
                                      "(or empty for an open network).</p><a href=/>&lt; Back</a>"));
    return;
  }
  saveWifi(ssid, pass);
  WiFi.disconnect();          // connect again with the new details
  wantConnect = screen == CONNECT || screen == PHONE;
  Serial.printf("Wi-Fi saved from phone: %s\n", ssid.c_str());
  server.send(200, "text/html", page("<div class=want><span class=k>Saved</span><b>" + esc(ssid) + "</b></div>"
                                     "<p>Watch the device screen: it is connecting now. "
                                     "Your phone may drop off the hotspot for a moment: rejoin NetWatch if it does.</p>"));
}

void handleForget() {
  if (!fromHotspot()) { denyNotHotspot(); return; }
  prefs.begin("netdet", false);
  prefs.clear();
  prefs.end();
  WiFi.disconnect();
  server.send(200, "text/html", page("<div class=want><span class=k>Done</span><b>Saved Wi-Fi forgotten</b></div><a href=/>&lt; Back</a>"));
}

// ---------- connection check ----------
struct PingResult { int ok, sumMs; volatile bool done; };

static void onPingOk(esp_ping_handle_t h, void* arg) {
  uint32_t ms;
  esp_ping_get_profile(h, ESP_PING_PROF_TIMEGAP, &ms, sizeof ms);
  PingResult* r = (PingResult*)arg;
  r->ok++;
  r->sumMs += ms;
}

static void onPingEnd(esp_ping_handle_t h, void* arg) { ((PingResult*)arg)->done = true; }

// Ping the router 5 times. Lag = average time, loss = % that never answered.
void pingRouter() {
  const int N = 5;
  PingResult r = {0, 0, false};
  esp_ping_config_t cfg = ESP_PING_DEFAULT_CONFIG();
  IPAddress gw = WiFi.gatewayIP();
  IP_ADDR4(&cfg.target_addr, gw[0], gw[1], gw[2], gw[3]);
  cfg.count = N;
  cfg.interval_ms = 200;
  cfg.timeout_ms = 1000;
  esp_ping_callbacks_t cb = {};
  cb.cb_args = &r;
  cb.on_ping_success = onPingOk;
  cb.on_ping_end = onPingEnd;

  pingMs = lossPct = -1;
  esp_ping_handle_t h;
  if (esp_ping_new_session(&cfg, &cb, &h) != ESP_OK) return;
  esp_ping_start(h);
  for (unsigned long t0 = millis(); !r.done && millis() - t0 < 8000;) delay(10);
  esp_ping_stop(h);
  esp_ping_delete_session(h);
  // ponytail: 0 answers is treated as "router blocks ping", not 100% loss; a dead link shows up in the speed test
  if (r.ok) { pingMs = r.sumMs / r.ok; lossPct = 100 * (N - r.ok) / N; }
}

// Download a test file and time it. Returns kbps, or -1 if the internet can't be reached.
int speedTest() {
  WiFiClientSecure client;
  client.setInsecure();  // no certificate check: we only count bytes, nothing secret is sent
  HTTPClient http;
  http.setTimeout(5000);
  if (!http.begin(client, SPEED_URL)) return -1;
  if (http.GET() != 200) { http.end(); return -1; }

  WiFiClient* s = http.getStreamPtr();
  uint8_t buf[1024];
  long bytes = 0;
  unsigned long t0 = millis();
  while ((http.connected() || s->available()) && millis() - t0 < 6000) {
    int n = s->available();
    if (n) bytes += s->read(buf, min(n, (int)sizeof buf));
    else delay(1);
  }
  unsigned long ms = millis() - t0;
  http.end();
  return ms ? bytes * 8 / ms : -1;  // bits per millisecond = kilobits per second
}

void runNetTest() {
  lastTest = millis();
  testing = true;
  if (screen == NETMON) drawNetmon();  // the phone page can start a test from any screen
  setLed(0, 0, 255);  // blue while testing

  netWhy = nullptr;
  if (!connectWifi()) {
    rssi = 0; pingMs = lossPct = kbps = -1;
    netWhy = "offline";
  } else {
    rssi = WiFi.RSSI();
    pingRouter();
    kbps = speedTest();
    if (kbps < 0)                     netWhy = "no internet";
    else if (rssi < BAD_RSSI)         netWhy = "very weak signal";
    else if (lossPct > BAD_LOSS_PCT)  netWhy = "packet loss";
    else if (pingMs > BAD_PING_MS)    netWhy = "slow ping";
    else if (kbps < BAD_KBPS)         netWhy = "slow speed";
  }
  netBad = netWhy != nullptr;
  netWeak = !netBad && WiFi.status() == WL_CONNECTED && rssi < WEAK_RSSI;
  testing = false;
  lastVerdict = netBad ? (netWhy && strcmp(netWhy, "offline") == 0 ? "OFFLINE" : "BAD") : netWeak ? "WEAK" : "GOOD";
  memmove(hist, hist + 1, 9 * sizeof(int));  // speed history for the phone page
  hist[9] = kbps;
  histCount = min(histCount + 1, 10);

  Serial.printf("Link: signal %d dBm  ping %d ms  loss %d%%  speed %d kbps  ->  %s\n",
                rssi, pingMs, lossPct, kbps, netBad ? netWhy : netWeak ? "WEAK signal" : "GOOD");
  updateLed();
  if (netBad) for (int i = 0; i < 3; i++) { beep(150); delay(100); }
  else if (netWeak) beep(120);
}

void startWatch();

// Open a screen that needs Wi-Fi. Not online (and no saved Wi-Fi works)? Go pick a network first;
// after the phone step succeeds we land here again (goal).
void openScreen(Screen s) {
  goal = s;
  if (!connectWifi()) {  // offline: connect from the phone page, then this screen opens by itself
    status("Connect on phone");
    delay(1200);
    screen = PHONE; phoneText = false; drawPhone();
    return;
  }
  screen = s;
  if (s == NETMON) {
    pingMs = lossPct = kbps = -1;
    runNetTest();
    drawNetmon();
    Serial.println("e = IP scan this network   d = test now   a = back");
  } else if (s == IPSCAN) { runIpScan(); drawIpScan(); }
  else if (s == WATCH)    startWatch();
}

// ---------- scans ----------
// ponytail: assumes a /24 network (x.x.x.1-254), true for almost every home/school router
void runIpScan() {
  foundCount = 0;
  sel = scrollTop = 0;
  if (!connectWifi()) return;

  status("IP scan... ~15s");
  setLed(0, 0, 255);
  IPAddress me = WiFi.localIP();
  Serial.printf("This ESP32: %s   Scanning %d.%d.%d.1-254 ", me.toString().c_str(), me[0], me[1], me[2]);

  struct netif* nif = (struct netif*)esp_netif_get_netif_impl(esp_netif_get_handle_from_ifkey("WIFI_STA_DEF"));
  const int BATCH = 5;  // lwIP's ARP table only holds ~10 entries, so ask a few at a time
  for (int start = 1; start <= 254; start += BATCH) {
    ArpCall calls[BATCH] = {};
    int n = min(BATCH, 255 - start);
    for (int k = 0; k < n; k++) {
      calls[k].nif = nif;
      IP4_ADDR(&calls[k].ip, me[0], me[1], me[2], start + k);
      tcpip_api_call(arpRequest, &calls[k].base);
    }
    delay(ARP_WAIT_MS);
    for (int k = 0; k < n; k++) {
      tcpip_api_call(arpLookup, &calls[k].base);
      if (calls[k].ok && foundCount < MAX_FOUND) {
        found[foundCount].ip = IPAddress(me[0], me[1], me[2], start + k);
        memcpy(found[foundCount].mac, calls[k].mac, 6);
        foundCount++;
      }
    }
    if (start % 50 == 1) Serial.print(".");
  }

  Serial.printf("\nFound %d devices\n", foundCount);
  for (int i = 0; i < foundCount; i++) {
    char mac[18];
    macToStr(found[i].mac, mac);
    Serial.printf("%2d  %-15s  %s  %s\n", i + 1, found[i].ip.toString().c_str(), mac, deviceKind(found[i]));
  }
  updateLed();
}

void runScan() {
  status("Scanning Wi-Fi...");
  setLed(0, 0, 255);  // blue while scanning

  netCount = WiFi.scanNetworks();
  if (netCount < 0) netCount = 0;

  bool seen[15] = {};
  int unsafe = 0;
  Serial.printf("\nFound %d networks\n", netCount);
  for (int i = 0; i < netCount; i++) {
    wifi_auth_mode_t m = WiFi.encryptionType(i);
    if (isUnsafe(m)) unsafe++;
    if (WiFi.channel(i) <= 14) seen[WiFi.channel(i)] = true;
    Serial.printf("%2d  %-32s ch%-2d %4d dBm  %s\n", i + 1, WiFi.SSID(i).c_str(), WiFi.channel(i),
                  WiFi.RSSI(i), securityName(m));
  }
  Serial.printf("Unsafe (open/WEP): %d\n", unsafe);

  chanCount = 0;
  for (int c = 1; c <= 14; c++) if (seen[c]) chans[chanCount++] = c;
  chanIdx = 0;
  buildView();

  updateLed();
  if (unsafe > 0) beep(150);
}

void checkDevices() {
  static unsigned long last = 0;
  if (millis() - last < 500) return;
  last = millis();

  int n = WiFi.softAPgetStationNum();
  if (n == devices) return;

  bool justCrossed = n >= WARN_DEVICES && devices < WARN_DEVICES;
  devices = n;
  Serial.printf("Devices connected: %d\n", devices);
  updateLed();
  if (screen == DEVICES) drawDevices();
  if (justCrossed) for (int i = 0; i < 3; i++) { beep(100); delay(100); }
}

// ---------- Network Watch ----------
bool isKnown(const uint8_t* mac) {
  for (int i = 0; i < knownCount; i++)
    if (memcmp(known[i].mac, mac, 6) == 0) return true;
  return false;
}

void trustAll() {  // add every device seen now to the known list
  for (int i = 0; i < foundCount && knownCount < MAX_FOUND; i++)
    if (!isKnown(found[i].mac)) known[knownCount++] = found[i];
  intruder = false;
  updateLed();
}

int countUnknown() {
  int n = 0;
  for (int i = 0; i < foundCount; i++) if (!isKnown(found[i].mac)) n++;
  return n;
}

void drawWatch() {
  header("NETWORK WATCH");
  oled.setCursor(0, 12);
  oled.printf("Known %d   Now %d", knownCount, foundCount);
  oled.setTextSize(2);
  oled.setCursor(0, 23);
  oled.print(intruder ? "NEW DEVICE" : "ALL CLEAR");
  oled.setTextSize(1);

  int y = 41;
  for (int i = 0; i < foundCount && y <= 56; i++) {
    if (isKnown(found[i].mac)) continue;
    oled.setCursor(0, y);
    oled.print("! ");
    oled.print(found[i].ip.toString());
    y += 8;
  }
  if (!intruder) { oled.setCursor(0, 48); oled.print("press=trust left=stop"); }
  oled.display();

  Serial.println("\n===== NETWORK WATCH =====");
  Serial.printf("Known: %d   Online now: %d   Status: %s\n", knownCount, foundCount,
                intruder ? "NEW DEVICE!" : "ALL CLEAR");
  Serial.printf("Next scan in %d s   e = trust new devices   a = stop watching\n", WATCH_SECONDS);
}

void startWatch() {
  runIpScan();
  if (WiFi.status() != WL_CONNECTED) { screen = MENU; drawMenu(); return; }
  trustAll();  // first scan = the devices that normally belong here
  Serial.printf("Learned %d devices as known. Watching...\n", knownCount);
  lastWatch = millis();
  drawWatch();
}

void watchStep() {
  runIpScan();
  lastWatch = millis();
  if (WiFi.status() != WL_CONNECTED) {  // an empty scan while offline must not look like "ALL CLEAR"
    status("Wi-Fi lost, retrying");
    for (int i = 0; i < 2; i++) { beep(200); delay(100); }
    return;
  }
  int unknown = countUnknown();
  for (int i = 0; i < foundCount; i++) {
    if (isKnown(found[i].mac)) continue;
    char mac[18];
    macToStr(found[i].mac, mac);
    Serial.printf("!!! NEW DEVICE: %s  %s\n", found[i].ip.toString().c_str(), mac);
  }
  bool wasIntruder = intruder;
  intruder = unknown > 0;
  updateLed();
  if (intruder && !wasIntruder) for (int i = 0; i < 5; i++) { beep(200); delay(100); }
  drawWatch();
}

// ---------- Signal Detector ----------
// Hot/cold game: follow one network's signal; the buzzer beeps faster as you get closer.
void startSignal(int i) {
  sigSsid = WiFi.SSID(i);
  if (sigSsid.length() == 0) sigSsid = "(hidden)";
  memcpy(sigBssid, WiFi.BSSID(i), 6);  // BSSID = the router's own MAC, so twins with the same name don't mix
  sigChan = WiFi.channel(i);
  sigRssi = WiFi.RSSI(i);
  sigMiss = 0;
  screen = SIGDET;
  drawSignal();
  Serial.printf("\n===== SIGNAL DETECTOR: %s (ch %d) =====\nWalk around: faster beeps = closer.   a = stop\n",
                sigSsid.c_str(), sigChan);
}

void signalStep() {  // quick scan of just that network's channel (~0.2 s)
  int n = WiFi.scanNetworks(false, true, false, 120, sigChan);
  bool seen = false;
  for (int i = 0; i < n && !seen; i++)
    if (memcmp(WiFi.BSSID(i), sigBssid, 6) == 0) {
      sigRssi = sigRssi * 0.5 + WiFi.RSSI(i) * 0.5;  // smooth out the jumps
      seen = true;
    }
  sigMiss = seen ? 0 : sigMiss + 1;
  drawSignal();
  Serial.printf("%s %d dBm  %d%%\n", sigMiss >= 3 ? "LOST" : "    ", (int)sigRssi, sigPct());
}

// ---------- Port check ----------
// Knocks on common "doors" (ports) of one device: an open port = a program is listening there.
// Only check devices you own or have permission to test.
void runPortScan(IPAddress ip) {
  portIp = ip;
  openCount = 0;
  if (WiFi.status() != WL_CONNECTED) return;
  char t[24];
  snprintf(t, sizeof t, "Checking .%d ...", ip[3]);
  status(t);
  setLed(0, 0, 255);
  Serial.printf("\nPort check %s\n", ip.toString().c_str());
  for (int i = 0; i < PORT_COUNT; i++) {
    WiFiClient c;
    if (c.connect(ip, PORT_LIST[i].num, PORT_TIMEOUT_MS)) {
      openPorts[openCount++] = i;
      c.stop();
      Serial.printf("  %5u open  %s%s\n", PORT_LIST[i].num, PORT_LIST[i].name, PORT_LIST[i].risky ? "  <-- risky, better closed" : "");
    }
  }
  Serial.printf("%d open port(s). e = check again   a = back to the list\n", openCount);
  updateLed();
}

void redraw() {  // put the current screen back after a phone-page action drew over it
  switch (screen) {
    case MENU:     drawMenu();    break;
    case SCAN:     drawScan();    break;
    case CONNECT:  drawConnect(); break;
    case NETMON:   drawNetmon();  break;
    case IPSCAN:   drawIpScan();  break;
    case WATCH:    drawWatch();   break;
    case DEVICES:  drawDevices(); break;
    case SIGDET:   drawSignal();  break;
    case PORTSCAN: drawPorts();   break;
    case PHONE:    drawPhone();   break;
  }
}

// ---------- main ----------
void setup() {
  Serial.begin(115200);
  pinMode(JOY_SW, INPUT_PULLUP);
  pinMode(BUZZER, OUTPUT);
  pinMode(ALERT_LIGHT, OUTPUT);
  ledTest();

  Wire.begin(OLED_SDA, OLED_SCL);
  Wire.beginTransmission(OLED_ADDR);
  if (Wire.endTransmission() != 0)
    Serial.println("OLED not found - check VCC/GND/SDA(21)/SCL(22). Running on Serial only.");
  oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
  if (FLIP_SCREEN) oled.setRotation(2);
  checkJoystick();

  WiFi.mode(WIFI_AP_STA);  // hotspot + scanner at the same time
  WiFi.softAP(AP_NAME, AP_PASS);
  Serial.printf("Hotspot '%s' started at %s\n", AP_NAME, WiFi.softAPIP().toString().c_str());

  dnsServer.start(53, "*", WiFi.softAPIP());  // every web address on the hotspot -> this device
  if (MDNS.begin(MDNS_NAME)) MDNS.addService("http", "tcp", 80);

  server.on("/", HTTP_GET, handleRoot);
  server.on("/wifi", HTTP_GET, handleWifi);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/forget", HTTP_POST, handleForget);
  server.on("/do", HTTP_POST, handleDo);
  server.onNotFound(handleNotFound);
  server.begin();

  beep(100);
  runScan();

  if (CONNECT_AT_BOOT) {  // only try when the saved network is in range: no 10 s wait for nothing
    String ssid, pass;
    loadWifi(ssid, pass);
    for (int i = 0; ssid.length() && i < netCount; i++)
      if (WiFi.SSID(i) == ssid) { connectTo(ssid, pass); break; }
  }
  drawMenu();
}
void backToMenu() {
  netBad = netWeak = intruder = false;  // warnings belong to the screen that raised them
  updateLed();
  screen = MENU;
  drawMenu();
}
// Faulty/loose OLED: every 5 s make sure it still answers. If it dropped out and came back, set it up
// again; otherwise re-send "start at line 0" so a picture shifted by a garbled message snaps back.
void oledCare() {
  static unsigned long last = 0;
  static bool lost = false;
  if (millis() - last < 5000) return;
  last = millis();
  Wire.beginTransmission(OLED_ADDR);
  bool answers = Wire.endTransmission() == 0;
  if (!answers) { if (!lost) Serial.println("OLED stopped answering - loose wire?"); lost = true; return; }
  if (lost) {
    lost = false;
    Serial.println("OLED back - setting it up again");
    oled.begin(SSD1306_SWITCHCAPVCC, OLED_ADDR);
    if (FLIP_SCREEN) oled.setRotation(2);
    redraw();
    return;
  }
  oled.ssd1306_command(SSD1306_SETSTARTLINE | 0);
  oled.ssd1306_command(SSD1306_SETDISPLAYOFFSET);
  oled.ssd1306_command(0);
}

void loop() {
  oledCare();
  dnsServer.processNextRequest();
  server.handleClient();
  checkDevices();
  if (wantTest)   { wantTest = false;   runNetTest(); redraw(); }   // buttons on the phone page
  if (wantIpScan) { wantIpScan = false; runIpScan();  redraw(); }
  if (screen == SIGDET) {
    if (millis() - lastSig > 250) { lastSig = millis(); signalStep(); }
    if (sigMiss < 3 && millis() - lastBeep > 1200UL - sigPct() * 12UL) { lastBeep = millis(); beep(25); }
  }
  static unsigned long lastLed = 0;
  if (millis() - lastLed > 300) { lastLed = millis(); updateLed(); }  // colour follows the screen / Wi-Fi state
  if (wantConnect) {  // password arrived from the phone page
    wantConnect = false;
    if (connectWifi() && goal != PHONE) openScreen(goal); else redraw();
  }
  if (screen == WATCH && millis() - lastWatch > WATCH_SECONDS * 1000UL) watchStep();
  if (screen == NETMON && millis() - lastTest > MONITOR_SECONDS * 1000UL) { runNetTest(); drawNetmon(); }

  Input in = readJoystick();
  if (in == NONE) return;

  switch (screen) {
    case MENU:
      {
        bool online = menuSel >= OFFLINE_COUNT;  // Up/Down stay on this slide, Right/Left flip slides
        int first = online ? OFFLINE_COUNT : 0, n = online ? MENU_COUNT - OFFLINE_COUNT : OFFLINE_COUNT;
        if (in == UP)    { menuSel = first + (menuSel - first + n - 1) % n; drawMenu(); }
        if (in == DOWN)  { menuSel = first + (menuSel - first + 1) % n; drawMenu(); }
        if (in == RIGHT && !online) { menuSel = OFFLINE_COUNT; drawMenu(); }
        if (in == LEFT && online)   { menuSel = 0; drawMenu(); }
      }
      if (in == PRESS) {
        if (menuSel == 0)      { goal = NETMON; screen = SCAN; runScan(); drawScan(); }
        else if (menuSel == 1) { goal = SIGDET; screen = SCAN; runScan(); drawScan(); }  // pick what to track
        else if (menuSel == 2) { screen = DEVICES; drawDevices(); }
        else if (menuSel == 3) { goal = PHONE; screen = PHONE; phoneText = false; drawPhone(); }
        else if (menuSel == 4) openScreen(IPSCAN);
        else                   openScreen(WATCH);
      }
      break;

    case SCAN:
      if (in == UP && sel > 0) { sel--; if (sel < scrollTop) scrollTop = sel; drawScan(); }
      if (in == DOWN && sel < viewCount - 1) { sel++; if (sel >= scrollTop + ROWS) scrollTop = sel - ROWS + 1; drawScan(); }
      if (in == RIGHT) { chanIdx = (chanIdx + 1) % (chanCount + 1); buildView(); drawScan(); }
      if (in == LEFT) {
        if (chanIdx == 0) backToMenu();
        else { chanIdx--; buildView(); drawScan(); }
      }
      if (in == PRESS) {
        if (!viewCount)          { runScan(); drawScan(); }
        else if (goal == SIGDET) startSignal(view[sel]);
        else                     startConnect(view[sel]);
      }
      break;

    case CONNECT:
      if (in == RIGHT) { phoneText = !phoneText; drawConnect(); }
      if (in == LEFT)  { screen = SCAN; drawScan(); }
      break;

    case SIGDET:
      if (in == LEFT) { runScan(); backToMenu(); }  // full scan: the quick one-channel scans replaced the list
      break;

    case PORTSCAN:
      if (in == PRESS) { runPortScan(portIp); drawPorts(); }
      if (in == LEFT)  { screen = IPSCAN; drawIpScan(); }
      break;

    case PHONE:
      if (in == RIGHT || in == PRESS) { phoneText = !phoneText; drawPhone(); }
      if (in == LEFT) backToMenu();
      break;

    case NETMON:
      if (in == PRESS) { netBad = false; screen = IPSCAN; runIpScan(); drawIpScan(); }
      if (in == RIGHT) { runNetTest(); drawNetmon(); }
      if (in == LEFT)  backToMenu();
      break;

    case WATCH:
      if (in == PRESS) { trustAll(); drawWatch(); }
      if (in == LEFT)  backToMenu();
      break;

    case IPSCAN:
      if (in == UP && sel > 0) { sel--; if (sel < scrollTop) scrollTop = sel; drawIpScan(); }
      if (in == DOWN && sel < foundCount - 1) { sel++; if (sel >= scrollTop + IP_ROWS) scrollTop = sel - IP_ROWS + 1; drawIpScan(); }
      if (in == PRESS && foundCount) { screen = PORTSCAN; runPortScan(found[sel].ip); drawPorts(); }
      if (in == RIGHT)                                 openScreen(IPSCAN);
      if (in == LEFT)                                  backToMenu();
      break;


    case DEVICES:
      if (in == LEFT) backToMenu();
      break;
  }
}


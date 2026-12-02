/*
  Magic Pencil  -  ESP32 + MPU6050 + push button
  ------------------------------------------------
  Hold the button and move the pencil in the air -> it draws on a screen.
  Release the button -> the pen lifts (the cursor still moves, but no line).

  How to use:
    1. Upload this code. Keep the pencil STILL on the table for 2 seconds
       while it starts (it is measuring the sensor's resting values).
    2. On a laptop or phone, connect to the Wi-Fi network:
           Name:      MagicPencil
           Password:  magic1234
       (Your device may say "no internet" - stay connected anyway.)
    3. Open a web browser and go to:   http://192.168.4.1
    4. Hold the button and draw!

  Wiring:
    MPU6050 VCC -> 3V3      MPU6050 GND -> GND
    MPU6050 SCL -> SCL      MPU6050 SDA -> SDA
    Button: top-left leg -> socket 25, bottom-right leg -> a GND pin on the board

  Arduino IDE: Board "ESP32 Dev Module". No extra libraries needed.
*/

#include <WiFi.h>
#include <WebServer.h>
#include <Wire.h>

// ===================== SETTINGS YOU CAN CHANGE =====================

const char *WIFI_NAME     = "MagicPencil";
const char *WIFI_PASSWORD = "magic1234";      // must be at least 8 characters

const int BUTTON_PIN = 25;
const int MPU_ADDR   = 0x68;

float SPEED = 8.0;          // how far the pen moves per degree you turn it

// If the pen moves the wrong way, flip these:
bool INVERT_LEFT_RIGHT = false;
bool INVERT_UP_DOWN    = false;

// Which sensor axis moves the pen (0 = X, 1 = Y, 2 = Z).
// If left/right and up/down are swapped or wrong, try other numbers.
int AXIS_LEFT_RIGHT = 2;
int AXIS_UP_DOWN    = 0;

const float DEADZONE = 1.5; // ignore tiny wobbles (degrees per second)

// ======================== WEB PAGE (drawing screen) ========================

const char PAGE[] PROGMEM = R"rawliteral(
<!DOCTYPE html>
<html>
<head>
<meta name="viewport" content="width=device-width, initial-scale=1, user-scalable=no">
<title>Magic Pencil</title>
<style>
  body { margin:0; font-family:sans-serif; background:#f4f4f4; overflow:hidden; }
  #bar { height:56px; display:flex; align-items:center; gap:8px; padding:0 10px;
         background:#2b2b3a; color:#fff; flex-wrap:wrap; }
  #bar b { margin-right:6px; }
  .col { width:30px; height:30px; border-radius:50%; border:3px solid #fff; cursor:pointer; }
  .col.on { border-color:#ffd54a; }
  button { padding:6px 12px; border:0; border-radius:6px; cursor:pointer; font-size:14px; }
  #status { margin-left:auto; font-size:14px; }
  #wrap { position:absolute; top:56px; left:0; right:0; bottom:0; }
  canvas { position:absolute; left:0; top:0; }
  #paper { background:#fff; }
</style>
</head>
<body>
<div id="bar">
  <b>Magic Pencil</b>
  <div class="col on" style="background:#222" onclick="pick(this,'#222')"></div>
  <div class="col" style="background:#e53935" onclick="pick(this,'#e53935')"></div>
  <div class="col" style="background:#1e88e5" onclick="pick(this,'#1e88e5')"></div>
  <div class="col" style="background:#43a047" onclick="pick(this,'#43a047')"></div>
  <div class="col" style="background:#fb8c00" onclick="pick(this,'#fb8c00')"></div>
  <input type="range" min="2" max="30" value="6" oninput="size=this.value">
  <button onclick="centre()">Centre</button>
  <button onclick="clearPaper()">Clear</button>
  <span id="status">Connecting...</span>
</div>
<div id="wrap">
  <canvas id="paper"></canvas>
  <canvas id="cursor"></canvas>
</div>
<script>
const paper = document.getElementById('paper'), pctx = paper.getContext('2d');
const cur = document.getElementById('cursor'), cctx = cur.getContext('2d');
const wrap = document.getElementById('wrap');
let W, H, x, y, colour = '#222', size = 6;

function setup() {
  W = wrap.clientWidth; H = wrap.clientHeight;
  for (const c of [paper, cur]) { c.width = W; c.height = H; }
  x = W / 2; y = H / 2;
}
function pick(el, c) {
  document.querySelectorAll('.col').forEach(e => e.classList.remove('on'));
  el.classList.add('on'); colour = c;
}
function centre() { x = W / 2; y = H / 2; }
function clearPaper() { pctx.clearRect(0, 0, W, H); }
function clamp(v, max) { return Math.max(0, Math.min(max, v)); }

function drawCursor(down) {
  cctx.clearRect(0, 0, W, H);
  cctx.beginPath();
  cctx.arc(x, y, down ? size / 2 + 3 : 10, 0, Math.PI * 2);
  cctx.strokeStyle = down ? colour : '#999';
  cctx.lineWidth = 2;
  cctx.stroke();
}

async function poll() {
  try {
    const r = await fetch('/data');
    const d = await r.json();
    const nx = clamp(x + d.dx, W), ny = clamp(y + d.dy, H);
    if (d.down) {
      pctx.beginPath();
      pctx.moveTo(x, y);
      pctx.lineTo(nx, ny);
      pctx.strokeStyle = colour;
      pctx.lineWidth = size;
      pctx.lineCap = 'round';
      pctx.stroke();
    }
    x = nx; y = ny;
    drawCursor(d.down);
    document.getElementById('status').textContent = d.down ? 'Drawing' : 'Pen up';
  } catch (e) {
    document.getElementById('status').textContent = 'Reconnecting...';
  }
  setTimeout(poll, 20);
}
setup();
poll();
</script>
</body>
</html>
)rawliteral";

// ============================ SENSOR ==============================

WebServer server(80);

float gyroBias[3] = {0, 0, 0};
float moveX = 0, moveY = 0;          // movement collected since the screen last asked
unsigned long lastRead = 0;

void writeRegister(byte reg, byte value) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(reg);
  Wire.write(value);
  Wire.endTransmission();
}

// Reads how fast the pencil is turning on each axis (degrees per second)
bool readGyro(float g[3]) {
  Wire.beginTransmission(MPU_ADDR);
  Wire.write(0x43);                                  // first gyro register
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((uint8_t)MPU_ADDR, (uint8_t)6) != 6) return false;
  for (int i = 0; i < 3; i++) {
    int high = Wire.read();
    int low  = Wire.read();
    int16_t raw = (int16_t)((high << 8) | low);
    g[i] = raw / 65.5;                               // +/-500 deg/s range
  }
  return true;
}

void calibrate() {
  Serial.println("Keep the pencil still... calibrating");
  float sum[3] = {0, 0, 0};
  int good = 0;
  for (int n = 0; n < 400; n++) {
    float g[3];
    if (readGyro(g)) {
      for (int i = 0; i < 3; i++) sum[i] += g[i];
      good++;
    }
    delay(5);
  }
  if (good > 0) for (int i = 0; i < 3; i++) gyroBias[i] = sum[i] / good;
  Serial.println("Calibration done");
}

// ============================ WEB SERVER ==============================

void handlePage() {
  server.send_P(200, "text/html", PAGE);
}

void handleData() {
  bool down = (digitalRead(BUTTON_PIN) == LOW);
  String json = "{\"dx\":" + String(moveX, 1) +
                ",\"dy\":" + String(moveY, 1) +
                ",\"down\":" + (down ? "1" : "0") + "}";
  moveX = 0;
  moveY = 0;
  server.send(200, "application/json", json);
}

// ================================ SETUP ================================

void setup() {
  Serial.begin(115200);
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  Wire.begin(21, 22);
  Wire.setClock(400000);
  writeRegister(0x6B, 0x00);   // wake the MPU6050 up
  writeRegister(0x1A, 0x03);   // smooth out jitter
  writeRegister(0x1B, 0x08);   // gyro range +/-500 deg/s
  delay(100);

  Wire.beginTransmission(MPU_ADDR);
  if (Wire.endTransmission() == 0) {
    Serial.println("MPU6050 found!");
  } else {
    Serial.println("MPU6050 NOT found - check the SDA/SCL/VCC/GND wires");
  }

  calibrate();

  WiFi.softAP(WIFI_NAME, WIFI_PASSWORD);
  server.on("/", handlePage);
  server.on("/data", handleData);
  server.begin();

  Serial.println();
  Serial.print("Connect to Wi-Fi \"");
  Serial.print(WIFI_NAME);
  Serial.print("\" (password ");
  Serial.print(WIFI_PASSWORD);
  Serial.println(")");
  Serial.print("Then open http://");
  Serial.println(WiFi.softAPIP());
  lastRead = millis();
}

// ================================ LOOP ================================

void loop() {
  server.handleClient();

  unsigned long now = millis();
  if (now - lastRead >= 5) {               // read the sensor 200 times a second
    float dt = (now - lastRead) / 1000.0;
    lastRead = now;

    float g[3];
    if (readGyro(g)) {
      for (int i = 0; i < 3; i++) {
        g[i] -= gyroBias[i];
        if (fabs(g[i]) < DEADZONE) g[i] = 0;
      }
      float lr = g[AXIS_LEFT_RIGHT] * (INVERT_LEFT_RIGHT ? 1 : -1);
      float ud = g[AXIS_UP_DOWN]    * (INVERT_UP_DOWN    ? 1 : -1);
      moveX += lr * dt * SPEED;
      moveY += ud * dt * SPEED;

      // don't pile up movement if no screen is connected
      moveX = constrain(moveX, -2000, 2000);
      moveY = constrain(moveY, -2000, 2000);
    }
  }
}

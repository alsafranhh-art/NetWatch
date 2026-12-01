// ESP32 + MPU6050 flight controller - v2
// - Never gets stuck: if the sensor is lost, it keeps retrying
// - Prints an I2C scan so you can see if the sensor is detected at all
// Wiring: 3V3->VCC, GND->GND, SDA(IO21)->SDA, SCL(IO22)->SCL

#include <Wire.h>
#include <math.h>

uint8_t MPU = 0x68;
float pitchZero = 0, rollZero = 0;
float pitchF = 0, rollF = 0;
int failCount = 0;

bool wakeMPU() {
  const uint8_t addrs[] = {0x68, 0x69};
  for (uint8_t a : addrs) {
    Wire.beginTransmission(a);
    Wire.write(0x6B);
    Wire.write(0);
    if (Wire.endTransmission() == 0) { MPU = a; return true; }
  }
  return false;
}

void scanBus() {
  Serial.print("I2C scan:");
  int n = 0;
  for (uint8_t a = 1; a < 127; a++) {
    Wire.beginTransmission(a);
    if (Wire.endTransmission() == 0) {
      Serial.print(" 0x");
      Serial.print(a, HEX);
      n++;
    }
  }
  if (n == 0) Serial.print(" nothing found");
  Serial.println();
}

bool readAngles(float &pitch, float &roll) {
  Wire.beginTransmission(MPU);
  Wire.write(0x3B);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)MPU, 6) != 6) return false;

  int16_t ax = (Wire.read() << 8) | Wire.read();
  int16_t ay = (Wire.read() << 8) | Wire.read();
  int16_t az = (Wire.read() << 8) | Wire.read();
  if (ax == 0 && ay == 0 && az == 0) return false;   // dead/loose sensor

  float x = ax / 16384.0, y = ay / 16384.0, z = az / 16384.0;
  roll  = atan2(y, z) * 180.0 / PI;
  pitch = atan2(-x, sqrt(y * y + z * z)) * 180.0 / PI;
  return true;
}

void connectMPU() {
  while (!wakeMPU()) {
    Serial.println("MPU6050 not found - check wiring");
    scanBus();
    delay(1000);
  }
  delay(100);

  float p, r, sp = 0, sr = 0;
  int n = 0;
  for (int i = 0; i < 100; i++) {
    if (readAngles(p, r)) { sp += p; sr += r; n++; }
    delay(5);
  }
  if (n > 0) { pitchZero = sp / n; rollZero = sr / n; }
  pitchF = rollF = 0;

  Serial.print("MPU6050 OK at 0x");
  Serial.println(MPU, HEX);
}

void setup() {
  Serial.begin(115200);
  delay(200);
  Wire.begin(21, 22);
  Wire.setTimeOut(50);
  connectMPU();
}

void loop() {
  float p, r;
  if (readAngles(p, r)) {
    failCount = 0;
    pitchF = 0.8 * pitchF + 0.2 * (p - pitchZero);
    rollF  = 0.8 * rollF  + 0.2 * (r - rollZero);
    Serial.print("pitch:");
    Serial.print(pitchF, 1);
    Serial.print(",roll:");
    Serial.println(rollF, 1);
  } else if (++failCount > 25) {
    Serial.println("MPU6050 not found - check wiring");
    connectMPU();
    failCount = 0;
  }
  delay(20);
}

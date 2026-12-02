// PCA9685 board tester: run it on a spare XIAO with ONLY the PCA9685 board on the bus (no OLED, nothing else).
// Wiring: SDA = D2 (GPIO3), SCL = D3 (GPIO4), VCC and V+ = 3V3, GND = GND, OE = GND.
// It checks, at several I2C clock speeds, that register writes are acknowledged AND read back correctly,
// then chases a 50% PWM pattern across all 16 channels so you can see the outputs move.
// Serial (115200): r = run the tests again, c = chase on/off, ? = help.
#include <Arduino.h>
#include <Wire.h>

static const int SDA_PIN = 3, SCL_PIN = 4;
static const uint8_t PCA = 0x40;
static const int ITER = 20;

static bool wr(uint8_t reg, const uint8_t *d, size_t n) {
  Wire.beginTransmission(PCA); Wire.write(reg); Wire.write(d, n);
  return Wire.endTransmission() == 0;
}
static bool rd(uint8_t reg, uint8_t *d, size_t n) {
  Wire.beginTransmission(PCA); Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom((int)PCA, (int)n) != (int)n) return false;
  for (size_t i = 0; i < n; i++) d[i] = Wire.read();
  return true;
}

struct Result { int w = 0, wn = 0, r = 0, rn = 0, v = 0, vn = 0; };

static Result testClock(uint32_t hz) {
  Wire.setClock(hz);
  Result res;
  for (int i = 0; i < ITER; i++) {
    uint8_t b[4], back[4];
    // sleep, then PRE_SCALE write + read-back
    b[0] = 0x10; res.wn++; res.w += wr(0x00, b, 1);
    b[0] = (uint8_t)(0x1E + (i & 3)); res.wn++; res.w += wr(0xFE, b, 1);
    res.rn++; bool ok = rd(0xFE, back, 1); res.r += ok; res.vn++; res.v += (ok && back[0] == b[0]);
    // wake, MODE1 read-back
    b[0] = 0x20; res.wn++; res.w += wr(0x00, b, 1);
    res.rn++; ok = rd(0x00, back, 1); res.r += ok; res.vn++; res.v += (ok && (back[0] & 0x3F) == 0x20);
    // channel registers (4 bytes) write + read-back
    uint16_t val = 256 * (i + 1);
    b[0] = 0; b[1] = 0; b[2] = val & 0xFF; b[3] = (val >> 8) & 0x0F;
    res.wn++; res.w += wr(0x06 + 4 * (i % 16), b, 4);
    res.rn++; ok = rd(0x06 + 4 * (i % 16), back, 4); res.r += ok;
    res.vn++; res.v += (ok && !memcmp(b, back, 4));
    delay(5);
  }
  return res;
}

static uint32_t bestClock = 10000;
static bool chase = true;

static void runTests() {
  Serial.println("\n== PCA9685 test: write / read / read-back verify, by I2C clock ==");
  bool present = false;
  Wire.beginTransmission(PCA); present = (Wire.endTransmission() == 0);
  Serial.printf("address 0x40 answers: %s\n", present ? "yes" : "NO (check wiring and power)");
  const uint32_t clocks[] = {400000, 100000, 50000, 10000};
  bestClock = 0;
  for (uint32_t hz : clocks) {
    Result r = testClock(hz);
    bool pass = r.w == r.wn && r.r == r.rn && r.v == r.vn;
    Serial.printf("  %6lu Hz: writes %2d/%2d  reads %2d/%2d  verified %2d/%2d  %s\n", (unsigned long)hz, r.w, r.wn, r.r, r.rn, r.v, r.vn, pass ? "PASS" : "FAIL");
    if (pass && !bestClock) bestClock = hz;
  }
  if (bestClock) Serial.printf("verdict: board is usable up to %lu Hz\n", (unsigned long)bestClock);
  else { Serial.println("verdict: board FAILS at every speed tried (bad board, or wiring/power)"); bestClock = 10000; }
}

static void setChannel(uint8_t ch, bool on) {
  uint8_t b[4] = {0, 0, 0, 0};
  if (on) { b[2] = 0xFF; b[3] = 0x07; } else { b[1] = 0; b[3] = 0x10; }   // 50% duty / full off
  wr(0x06 + 4 * ch, b, 4);
}

static void help() { Serial.println("commands: r = rerun tests | c = chase on/off | ? = help"); }

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis(); while (!Serial && millis() - t0 < 3000) delay(10);
  pinMode(SDA_PIN, INPUT); pinMode(SCL_PIN, INPUT);
  int sda = 0, scl = 0;
  for (int i = 0; i < 200; i++) { sda += digitalRead(SDA_PIN); scl += digitalRead(SCL_PIN); delay(1); }
  Serial.printf("\nPCA9685 tester. Idle line levels: SDA high %d/200, SCL high %d/200 (200/200 = pulled up)\n", sda, scl);
  Wire.setPins(SDA_PIN, SCL_PIN);
  Wire.begin();
  runTests();
  uint8_t on[2] = {0x20, 0};     // MODE1: wake, auto-increment
  Wire.setClock(bestClock); wr(0x00, on, 1);
  help();
}

void loop() {
  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'r') runTests();
    else if (c == 'c') { chase = !chase; Serial.println(chase ? "chase on" : "chase off"); }
    else if (c == '?') help();
  }
  static uint8_t ch = 0; static uint32_t last = 0;
  if (chase && millis() - last > 150) {
    last = millis();
    Wire.setClock(bestClock);
    setChannel((ch + 15) % 16, false);
    setChannel(ch, true);
    ch = (ch + 1) % 16;
  }
}

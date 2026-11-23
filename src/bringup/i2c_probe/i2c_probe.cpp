// I2C probe: which kinds of writes to the OLED and PCA9685 succeed? Prints Wire.endTransmission() codes
// (0 ok, 1 too long, 2 NACK on address, 3 NACK on data, 4 other, 5 timeout).
#include <Arduino.h>
#include <Wire.h>

static uint8_t tx(uint8_t addr, const uint8_t *d, size_t n) {
  Wire.beginTransmission(addr);
  Wire.write(d, n);
  return Wire.endTransmission();
}

static void probeRound(uint32_t hz) {
  Wire.setClock(hz);
  uint8_t m1[] = {0x00, 0x20};                       // PCA9685 MODE1
  uint8_t pwm[] = {0x06, 0x00, 0x00, 0xFF, 0x07};    // PCA9685 channel 0, 5-byte write
  uint8_t oled[] = {0x00, 0xAF};                     // SSD1309 display on
  uint8_t e1 = 0, e2 = 0, e3 = 0, bad1 = 0, bad2 = 0, bad3 = 0;
  for (int i = 0; i < 10; i++) {
    e1 = tx(0x40, m1, 2);  bad1 += e1 != 0;
    e2 = tx(0x40, pwm, 5); bad2 += e2 != 0;
    e3 = tx(0x3C, oled, 2); bad3 += e3 != 0;
    delay(20);
  }
  Serial.printf("%6lu Hz | PCA 2-byte: %d/10 bad (last code %d) | PCA 5-byte: %d/10 bad (last %d) | OLED 2-byte: %d/10 bad (last %d)\n",
                (unsigned long)hz, bad1, e1, bad2, e2, bad3, e3);
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis(); while (!Serial && millis() - t0 < 3000) delay(10);
  // Raw line levels before the I2C driver starts (no internal pull-ups): idle I2C lines should read 1 (pulled up by the modules).
  pinMode(3, INPUT); pinMode(4, INPUT);
  int sdaHi = 0, sclHi = 0;
  for (int i = 0; i < 200; i++) { sdaHi += digitalRead(3); sclHi += digitalRead(4); delay(1); }
  Serial.printf("\nBUS LEVELS (idle, 200 samples): SDA high %d/200, SCL high %d/200  (200/200 each = healthy pulled-up bus)\n", sdaHi, sclHi);
  Serial.println("starting Wire...");
  Wire.setPins(3, 4);
  Wire.begin();
  Serial.println("I2C probe (SDA=GPIO3, SCL=GPIO4)");
}

static void readTest() {
  // Pointer-only write (1 byte), then read MODE1/MODE2/PRESCALE. A live PCA9685 answers 0x11 / 0x04 / 0x1E after reset.
  uint8_t ptr = 0x00;
  uint8_t e = tx(0x40, &ptr, 1);
  Wire.beginTransmission(0x40); Wire.write((uint8_t)0x00); uint8_t e2 = Wire.endTransmission(false);
  int got = Wire.requestFrom(0x40, 3);
  uint8_t b[3] = {0xFF, 0xFF, 0xFF};
  for (int i = 0; i < got && i < 3; i++) b[i] = Wire.read();
  Serial.printf("READ  | pointer-only write code %d | repeated-start code %d | read %d bytes: MODE1=0x%02X MODE2=0x%02X SUBADR1=0x%02X\n", e, e2, got, b[0], b[1], b[2]);
  uint8_t allcall[] = {0x00, 0x20};
  Serial.printf("ALLCALL 0x70 write code: %d\n", tx(0x70, allcall, 2));
}

void loop() {
  readTest();
  probeRound(10000);
  probeRound(50000);
  probeRound(100000);
  probeRound(400000);
  delay(1500);
}

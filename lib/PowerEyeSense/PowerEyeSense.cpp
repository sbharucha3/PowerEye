#include "PowerEyeSense.h"
#include <SPI.h>
#include <Wire.h>
#include <U8g2lib.h>
#include <math.h>
#include "esp_timer.h"
#include "WaveformAnalysis.h"

namespace pe {
namespace {

// ---------- pins (XIAO ESP32-S3) ----------
const int PIN_SCK = D5, PIN_MISO = D7, PIN_MOSI = D6;
const int PIN_CS_ADC = D0, PIN_CS_CLK = D4, PIN_DRDY = D1;
const int SDA_PIN = 3, SCL_PIN = 4;            // D2, D3
const uint8_t PCA_ADDR = 0x40;

// ---------- LED wiring on the PCA9685 (change here if the LEDs sit on other channels) ----------
// Five bi-color LEDs, as in schematic v3.0: LED k red = channel 2(k-1), green = channel 2(k-1)+1.
enum : uint8_t { LED_CURRENT = 0, LED_VOLTAGE, LED_FREQUENCY, LED_ANOMALY, LED_BATTERY, N_LEDS };
inline uint8_t ledRed(uint8_t led)   { return 2 * led; }
inline uint8_t ledGreen(uint8_t led) { return 2 * led + 1; }
const uint16_t LED_DUTY = 500;                 // ~12% of 4095: bright enough indoors, light on the battery

// ---------- scaling (verified on the bench 2026-11-11) ----------
const double LSB_V = 1.2 / 8388608.0;          // ADS131M02 gain 1
const double GAIN_V = 2.0, GAIN_I = 8.2;       // AMC3330 / AMC3301
const double DIV_RATIO = 499.0;                // mains-build divider (996k + 2k) / 2k
const double SHUNT_OHM = 0.002;

// ---------- local OLED guidance ----------
const float V_LO = 108.0f, V_HI = 132.0f;      // nominal 120 V +/- 10%; browser limits are per-node
const float I_MAX = 15.0f;                     // above this: bad (15 A design limit)
const float I_MAX_CLEAR = 14.7f;               // hysteresis: must fall below this to go good again
const float F_LO = 59.5f, F_HI = 60.5f;        // frequency LED: green inside 60 Hz +/- 0.5 Hz
const float V_THD_MAX = 8.0f;                  // anomaly LED: voltage THD above 8 % (IEEE 519, < 1 kV) = red
const double NO_INPUT_EVM_V = 0.020;           // below 20 mV RMS at the voltage EVM = nothing connected

const int N_SAMPLES = 2400;                    // 0.6 s at 4 kSPS = 36 cycles of 60 Hz
const float SAMPLES_PER_SECOND = 4000.0f;

SPIClass adcSpi(HSPI);                         // the radio owns the global SPI (FSPI)
// Portrait: content turned 90 deg clockwise, so the screen is 64 px wide x 128 px tall (layout in drawRows).
U8G2_SSD1309_128X64_NONAME0_F_HW_I2C oled(U8G2_R1, U8X8_PIN_NONE);
// Waveform buffers for the frequency/THD analysis (19.2 KB). Allocated in begin(), so firmware that links this
// library without sensing (the hub) does not lose that RAM.
float* voltageSamples = nullptr;
float* currentSamples = nullptr;

TaskHandle_t taskH = nullptr;
portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
Reading shared = {};
uint32_t sharedMs = 0;
volatile LinkState link = LINK_NONE;
volatile bool adcOk = false;
bool started = false;
uint8_t displayNodeId = 0;
bool showNodeLabel = false;

// ---------- perf counters (see perfSnapshot) ----------
portMUX_TYPE perfMux = portMUX_INITIALIZER_UNLOCKED;
struct PerfAcc { uint64_t busyUs; uint32_t maxUs, rmsMaxUs, oledMaxUs, ledMaxUs, anaMaxUs; } perfAcc = {};
volatile uint32_t perfDrdy = 0;     // written only by the DRDY ISR
volatile uint32_t perfFrames = 0;   // written only by the sense task
uint32_t perfDrdyBase = 0, perfFramesBase = 0;   // touched only by perfSnapshot()

// Busy time is summed locally in the sense task and published every 64 stretches, so the
// per-frame cost is two timer reads instead of a cross-core lock 4000 times a second.
uint64_t perfLocBusyUs = 0;   // sense task only
uint32_t perfLocMaxUs = 0;
uint8_t  perfLocN = 0;
inline void perfFlushBusy() {
  portENTER_CRITICAL(&perfMux);
  perfAcc.busyUs += perfLocBusyUs;
  if (perfLocMaxUs > perfAcc.maxUs) perfAcc.maxUs = perfLocMaxUs;
  portEXIT_CRITICAL(&perfMux);
  perfLocBusyUs = 0; perfLocMaxUs = 0; perfLocN = 0;
}
inline void perfAddBusy(int64_t t0, bool flushNow = false) {
  uint32_t d = (uint32_t)(esp_timer_get_time() - t0);
  perfLocBusyUs += d;
  if (d > perfLocMaxUs) perfLocMaxUs = d;
  if (flushNow || ++perfLocN >= 64) perfFlushBusy();
}
inline void perfMaxOf(uint32_t PerfAcc::*field, int64_t t0) {
  uint32_t d = (uint32_t)(esp_timer_get_time() - t0);
  portENTER_CRITICAL(&perfMux);
  if (d > perfAcc.*field) perfAcc.*field = d;
  portEXIT_CRITICAL(&perfMux);
}

void IRAM_ATTR onDrdy() {
  perfDrdy = perfDrdy + 1;
  BaseType_t hp = pdFALSE;
  if (taskH) vTaskNotifyGiveFromISR(taskH, &hp);
  if (hp) portYIELD_FROM_ISR();
}

// ---------- PCA9685 ----------
// The PCA9685 on this wiring only accepts writes at a slow bus clock (bench test 2026-11-23: fine at 10 kHz,
// fails at 100 kHz and up), while the OLED is happy at 400 kHz. So PCA writes drop the clock to 10 kHz,
// retry up to 3 times, then restore the fast clock for the OLED. Real fix: shorter wires / stronger pull-ups.
const uint32_t PCA_HZ = 10000, OLED_HZ = 400000;
bool pcaTx(const uint8_t *d, size_t n) {
  Wire.setClock(PCA_HZ);
  bool ok = false;
  for (int t = 0; t < 3 && !ok; t++) {
    Wire.beginTransmission(PCA_ADDR);
    Wire.write(d, n);
    ok = (Wire.endTransmission() == 0);
  }
  Wire.setClock(OLED_HZ);
  return ok;
}
void pcaWrite(uint8_t reg, uint8_t val) {
  uint8_t b[2] = {reg, val};
  pcaTx(b, 2);
}
void pcaInit() {
  pcaWrite(0x00, 0x10);
  pcaWrite(0xFE, (uint8_t)(25000000.0f / (4096.0f * 1000.0f) - 1.0f + 0.5f));  // 1 kHz PWM
  pcaWrite(0x01, 0x04);
  pcaWrite(0x00, 0x20);
  delay(1);
  pcaWrite(0x00, 0xA0);
}
void ledSet(uint8_t ch, uint16_t duty) {
  uint16_t on = 0, off = duty;
  if (duty == 0) { on = 0; off = 0x1000; }
  else if (duty >= 4095) { on = 0x1000; off = 0; }
  uint8_t b[5] = {(uint8_t)(0x06 + 4 * ch), (uint8_t)(on & 0xFF), (uint8_t)(on >> 8), (uint8_t)(off & 0xFF), (uint8_t)(off >> 8)};
  pcaTx(b, 5);
}

// bi-color LED helper: r/g = 0 or 1
uint8_t cache[2 * N_LEDS];
void setLed(uint8_t led, bool r, bool g) {
  uint8_t k = 2 * led;
  if (cache[k] != r) { ledSet(ledRed(led), r ? LED_DUTY : 0); cache[k] = r; }
  if (cache[k + 1] != g) { ledSet(ledGreen(led), g ? LED_DUTY : 0); cache[k + 1] = g; }
}

// Per-parameter verdicts from the last finished window, read by ledTick(). Written and read on the sense task only.
enum LedLevel : uint8_t { LV_OFF = 0, LV_GOOD, LV_BAD };
LedLevel lvCurrent = LV_OFF, lvVoltage = LV_OFF, lvFrequency = LV_OFF, lvAnomaly = LV_OFF;

// Called often from the sample loop; only touches the bus when a LED actually changes.
//   LED 1 current, LED 2 voltage, LED 3 frequency: off = no reading, green = in range, red = out of range.
//   LED 4 anomaly: green = normal, red = clipping or high voltage THD, alternating red/green = trip or ADC fault.
//   LED 5 battery / power: the prototype has no battery sense, so it shows supply and link instead:
//     green = powered and linked (or standalone), orange blink = searching for the hub, red = radio fault.
void ledTick(SigState s, bool fault) {
  int64_t tPerf = esp_timer_get_time();
  uint32_t t = millis();
  bool phase = (t / 125) & 1;          // trip/fault alternate every 125 ms (8 Hz)
  bool dead = fault || s == SIG_TRIP || s == SIG_NO_INPUT;
  auto show = [](uint8_t led, LedLevel v) { setLed(led, v == LV_BAD, v == LV_GOOD); };
  show(LED_CURRENT,   dead ? LV_OFF : lvCurrent);
  show(LED_VOLTAGE,   dead ? LV_OFF : lvVoltage);
  show(LED_FREQUENCY, dead ? LV_OFF : lvFrequency);
  if (fault || s == SIG_TRIP) setLed(LED_ANOMALY, phase, !phase);
  else                        show(LED_ANOMALY, s == SIG_NO_INPUT ? LV_OFF : lvAnomaly);
  switch (link) {
    case LINK_OK:     setLed(LED_BATTERY, false, true); break;
    case LINK_SEARCH: setLed(LED_BATTERY, (t / 500) & 1, (t / 500) & 1); break;
    case LINK_FAULT:  setLed(LED_BATTERY, true, false); break;
    default:          setLed(LED_BATTERY, false, true); break;   // LINK_NONE (standalone): steady green = powered
  }
  perfMaxOf(&PerfAcc::ledMaxUs, tPerf);
}

// ---------- ADS131M02 / LTC6903 ----------
uint16_t ltcWord(double f) {
  int oct = (int)floor(log2(f / 1039.0)); if (oct < 0) oct = 0; if (oct > 15) oct = 15;
  int dac = (int)lround(2048.0 - 2078.0 * pow(2.0, 10 + oct) / f);
  if (dac < 0) dac = 0; if (dac > 1023) dac = 1023;
  return (uint16_t)((oct << 12) | (dac << 2));
}
void ltcProgram(uint16_t w) {
  adcSpi.beginTransaction(SPISettings(1000000, MSBFIRST, SPI_MODE0));
  digitalWrite(PIN_CS_CLK, LOW); delayMicroseconds(2);
  adcSpi.transfer16(w);
  delayMicroseconds(2); digitalWrite(PIN_CS_CLK, HIGH);
  adcSpi.endTransaction();
}
void adcFrame(uint16_t cmd, uint8_t *rx) {
  uint8_t tx[12] = {(uint8_t)(cmd >> 8), (uint8_t)(cmd & 0xFF), 0, 0, 0, 0, 0, 0, 0, 0, 0, 0};
  adcSpi.beginTransaction(SPISettings(2000000, MSBFIRST, SPI_MODE1));
  digitalWrite(PIN_CS_ADC, LOW); delayMicroseconds(1);
  adcSpi.transferBytes(tx, rx, 12);
  delayMicroseconds(1); digitalWrite(PIN_CS_ADC, HIGH);
  adcSpi.endTransaction();
}
int32_t s24(const uint8_t *p) {
  int32_t v = ((int32_t)p[0] << 16) | ((int32_t)p[1] << 8) | p[2];
  return (v & 0x800000) ? (v | 0xFF000000) : v;
}
uint16_t adcReadReg(uint8_t a) {
  uint8_t rx[12];
  adcFrame(0xA000 | ((uint16_t)a << 7), rx);
  adcFrame(0x0000, rx);
  return ((uint16_t)rx[0] << 8) | rx[1];
}
bool adcInit() {
  ltcProgram(ltcWord(8192000.0));
  delay(20);
  uint8_t rx[12];
  adcFrame(0x0011, rx);                 // RESET
  delay(10);
  adcFrame(0x0000, rx);
  uint16_t reply = ((uint16_t)rx[0] << 8) | rx[1];
  uint16_t id = adcReadReg(0x00);
  return reply == 0xFF22 && (id >> 8) == 0x22;
}

// ---------- OLED ----------
// A missing or failing OLED makes every frame wait on I2C timeouts. On the bench that stretched one
// reading from about 0.6 s to about 5 s, and lora_star's readSensors() sends 0 V / 0 A for any reading
// older than 3 s. So check every 5 s that the OLED answers, skip drawing while it doesn't, and
// re-initialise it when it comes back.
// KEY: do not remove or change without asking Tomas (hardware lead). A missing OLED otherwise stalls every window on I2C timeouts and the
// node reports 0 V / 0 A (teammates' fix, Nov 30).
bool oledReady(uint32_t now) {
  static bool ok = true, checked = false;
  static uint32_t lastCheck = 0;
  if (!checked || now - lastCheck >= 5000) {
    checked = true;
    lastCheck = now;
    Wire.beginTransmission(0x3C);
    bool answers = (Wire.endTransmission() == 0);
    if (answers && !ok) { oled.initDisplay(); oled.setPowerSave(0); }
    ok = answers;
  }
  return ok;
}

// Portrait layout, 64 x 128: small font 12 chars/line, big font 9 chars/line.
void drawRows(const Reading &r, bool fault) {
  char vBig[16], iBig[16], vIn[16], iIn[16], node[16];
  const char *vStat, *iStat;
  if (fault) {
    snprintf(vBig, sizeof vBig, "ADC FAULT"); snprintf(iBig, sizeof iBig, "--");
    snprintf(vIn, sizeof vIn, "check wiring"); iIn[0] = 0;
    vStat = "--"; iStat = "--";
  } else if (r.state == SIG_TRIP || r.state == SIG_NO_INPUT) {
    snprintf(vBig, sizeof vBig, "--.-V"); snprintf(iBig, sizeof iBig, "--.--A");
    snprintf(vIn, sizeof vIn, "--.-mV in"); snprintf(iIn, sizeof iIn, "--.-mV in");
    vStat = iStat = (r.state == SIG_TRIP) ? "TRIP" : "NO INPUT";
  } else {
    snprintf(vBig, sizeof vBig, "%.1fV", r.vLine);
    snprintf(iBig, sizeof iBig, "%.2fA", r.iLine);
    snprintf(vIn, sizeof vIn, r.vEvmMv < 1000 ? "%.1fmV in" : "%.0fmV in", r.vEvmMv);
    snprintf(iIn, sizeof iIn, "%.1fmV in", r.iEvmMv);
    vStat = (r.vLine >= V_LO && r.vLine <= V_HI) ? "OK" : "OUT OF RANGE";
    iStat = r.iLine > I_MAX ? "HIGH" : "OK";
  }
  if (!showNodeLabel)      snprintf(node, sizeof node, "PowerEye");
  else if (displayNodeId)  snprintf(node, sizeof node, "Node %u", displayNodeId);
  else                     snprintf(node, sizeof node, "Node ?");
  oled.clearBuffer();
  oled.setFont(u8g2_font_7x13B_tr);
  oled.drawStr(0, 11, node);
  oled.drawStr(0, 41, vBig);
  oled.drawStr(0, 101, iBig);
  oled.drawHLine(0, 15, 64);
  oled.drawHLine(0, 72, 64);
  oled.setFont(u8g2_font_5x8_tr);
  oled.drawStr(0, 26, "VOLTAGE");
  oled.drawStr(0, 53, vStat);
  oled.drawStr(0, 64, vIn);
  oled.drawStr(0, 84, "CURRENT");
  oled.drawStr(0, 112, iStat);
  oled.drawStr(0, 123, iIn);
  oled.sendBuffer();
}

void splash() {
  oled.clearBuffer();
  oled.setFont(u8g2_font_7x13B_tr);
  oled.drawStr(4, 56, "PowerEye");
  oled.setFont(u8g2_font_5x8_tr);
  oled.drawStr(12, 74, "starting");
  oled.drawStr(7, 84, "sensors...");
  oled.sendBuffer();
}

// ---------- main sense task ----------
void senseTask(void *) {
  Wire.setPins(SDA_PIN, SCL_PIN);
  oled.begin();
  Wire.setClock(400000);
  oled.setBusClock(400000);
  pcaInit();
  for (uint8_t i = 0; i < 2 * N_LEDS; i++) { ledSet(i, 0); cache[i] = 0; }
  splash();
  // boot self-test: each LED red then green, LED 1 to LED 5 (shows the wiring is right)
  for (uint8_t i = 0; i < 2 * N_LEDS; i++) { ledSet(i, LED_DUTY); delay(150); ledSet(i, 0); }

  pinMode(PIN_CS_ADC, OUTPUT); digitalWrite(PIN_CS_ADC, HIGH);
  pinMode(PIN_CS_CLK, OUTPUT); digitalWrite(PIN_CS_CLK, HIGH);
  pinMode(PIN_DRDY, INPUT_PULLUP);
  adcSpi.begin(PIN_SCK, PIN_MISO, PIN_MOSI, -1);
  adcOk = adcInit();
  attachInterrupt(digitalPinToInterrupt(PIN_DRDY), onDrdy, FALLING);

  Reading cur = {};
  uint32_t seq = 0;
  for (;;) {
    if (!adcOk) {                                   // retry every 2 s, show the fault meanwhile
      cur.adcOk = false; cur.state = SIG_NO_INPUT;
      if (oledReady(millis())) { int64_t tOled = esp_timer_get_time(); drawRows(cur, true); perfMaxOf(&PerfAcc::oledMaxUs, tOled); }
      for (int i = 0; i < 20; i++) { ledTick(SIG_NO_INPUT, true); vTaskDelay(pdMS_TO_TICKS(100)); }
      adcOk = adcInit();
      continue;
    }
    double s0 = 0, q0 = 0, s1 = 0, q1 = 0;
    int32_t mn0 = INT32_MAX, mx0 = INT32_MIN, mn1 = INT32_MAX, mx1 = INT32_MIN;
    int n = 0, misses = 0;
    uint8_t rx[12];
    while (n < N_SAMPLES) {
      bool woke = ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(30));
      int64_t tWake = esp_timer_get_time();
      if (!woke) {
        ledTick(cur.state, false);
        bool giveUp = (++misses > 5);
        perfAddBusy(tWake, true);
        if (giveUp) { adcOk = false; break; }
        continue;
      }
      adcFrame(0x0000, rx);
      perfFrames = perfFrames + 1;
      int32_t c0 = s24(rx + 3), c1 = s24(rx + 6);
      if (voltageSamples) {
        voltageSamples[n] = (float)c0 * (float)(LSB_V / GAIN_V * DIV_RATIO);
        currentSamples[n] = (float)c1 * (float)(LSB_V / GAIN_I / SHUNT_OHM);
      }
      s0 += c0; q0 += (double)c0 * c0; s1 += c1; q1 += (double)c1 * c1;
      if (c0 < mn0) mn0 = c0; if (c0 > mx0) mx0 = c0;
      if (c1 < mn1) mn1 = c1; if (c1 > mx1) mx1 = c1;
      n++;
      if ((n & 63) == 0) ledTick(cur.state, false);
      perfAddBusy(tWake);
    }
    if (n < N_SAMPLES) continue;

    int64_t tFin = esp_timer_get_time();   // window-finish stretch: RMS + LEDs + OLED
    double m0 = s0 / n;
    double rms0 = sqrt(fmax(0.0, q0 / n - m0 * m0)) * LSB_V;
    double rms1 = sqrt(fmax(0.0, q1 / n - (s1 / n) * (s1 / n))) * LSB_V;
    double pp0 = (mx0 - mn0) * LSB_V;
    bool clip = (mx0 > 8200000 || mn0 < -8200000 || mx1 > 8200000 || mn1 < -8200000);

    double vEvm = rms0 / GAIN_V, iEvm = rms1 / GAIN_I;
    bool noInput = (vEvm < NO_INPUT_EVM_V) || (fabs(m0 * LSB_V) > 1.0 && pp0 < 0.02);
    float vLine = (float)(vEvm * DIV_RATIO), iLine = (float)(iEvm / SHUNT_OHM);

    perfMaxOf(&PerfAcc::rmsMaxUs, tFin);   // statistics only; the state logic below is trivial

    static bool iHigh = false;                      // hysteresis so 15.0 A does not flicker good/bad
    if (iLine > I_MAX) iHigh = true; else if (iLine < I_MAX_CLEAR) iHigh = false;
    uint32_t now = millis();
    SigState st;
    // TRIP = both channels dropped to zero after the unit was active before (not right after boot)
    static bool wasActive = false;
    if (!noInput) wasActive = true;
    if (noInput)                         st = (wasActive && iLine < 0.5f) ? SIG_TRIP : SIG_NO_INPUT;
    else if (!clip && !iHigh)              st = SIG_GOOD; // per-node voltage limits are evaluated by the browser
    else                                 st = SIG_BAD;

    cur.valid = true; cur.adcOk = true; cur.state = st;
    cur.vEvmMv = (float)(vEvm * 1e3); cur.iEvmMv = (float)(iEvm * 1e3);
    cur.vLine = noInput ? 0 : vLine;  cur.iLine = noInput ? 0 : iLine;
    if (noInput) { cur.vEvmMv = 0; cur.iEvmMv = 0; }
    WaveformMetrics metrics = {};
    // No input: there is no frequency or THD to find, so skip the fit (it is the slowest part of a window and
    // fitting noise can take its most expensive search path). All values stay "not available".
    if (!noInput && voltageSamples) {
      int64_t tAna = esp_timer_get_time();
      analyzeWaveforms(voltageSamples, currentSamples, N_SAMPLES, SAMPLES_PER_SECOND, metrics);
      perfMaxOf(&PerfAcc::anaMaxUs, tAna);
    }
    cur.frequencyValid = metrics.frequencyValid;
    cur.voltageThdValid = metrics.voltageThdValid;
    cur.currentThdValid = metrics.currentThdValid;
    cur.frequencyHz = metrics.frequencyHz;
    cur.voltageThdPct = metrics.voltageThdPct;
    cur.currentThdPct = metrics.currentThdPct;
    cur.seq = ++seq;

    if (noInput) { lvCurrent = lvVoltage = lvFrequency = lvAnomaly = LV_OFF; }
    else {
      lvCurrent   = (iHigh || clip) ? LV_BAD : LV_GOOD;
      lvVoltage   = (vLine < V_LO || vLine > V_HI) ? LV_BAD : LV_GOOD;
      lvFrequency = !metrics.frequencyValid ? LV_OFF
                  : (metrics.frequencyHz < F_LO || metrics.frequencyHz > F_HI) ? LV_BAD : LV_GOOD;
      lvAnomaly   = (clip || (metrics.voltageThdValid && metrics.voltageThdPct > V_THD_MAX)) ? LV_BAD : LV_GOOD;
    }

    portENTER_CRITICAL(&mux);
    shared = cur; sharedMs = now;
    portEXIT_CRITICAL(&mux);

    ledTick(st, false);
    if (oledReady(now)) {
      int64_t tOled = esp_timer_get_time();
      drawRows(cur, false);
      perfMaxOf(&PerfAcc::oledMaxUs, tOled);
    }
    perfAddBusy(tFin, true);
  }
}

}  // namespace

void begin() {
  if (!voltageSamples) voltageSamples = (float*)malloc(sizeof(float) * N_SAMPLES);
  if (!currentSamples) currentSamples = (float*)malloc(sizeof(float) * N_SAMPLES);
  if (!voltageSamples || !currentSamples) { free(voltageSamples); free(currentSamples); voltageSamples = currentSamples = nullptr; }
  if (started) return;
  started = true;
  xTaskCreatePinnedToCore(senseTask, "pe_sense", 8192, nullptr, 2, &taskH, 0);
}

void setNodeId(uint8_t id) {
  displayNodeId = id;
  showNodeLabel = true;
}

bool latest(Reading &out) {
  portENTER_CRITICAL(&mux);
  out = shared;
  uint32_t t = sharedMs;
  portEXIT_CRITICAL(&mux);
  out.ageMs = millis() - t;
  return out.valid;
}

void setLink(LinkState s) { link = s; }

void perfSnapshot(PerfStats &out, bool reset) {
  out = {};
  if (!taskH) return;
  out.running = true;
  portENTER_CRITICAL(&perfMux);
  out.busyUs = perfAcc.busyUs; out.maxUs = perfAcc.maxUs;
  out.rmsMaxUs = perfAcc.rmsMaxUs; out.oledMaxUs = perfAcc.oledMaxUs; out.ledMaxUs = perfAcc.ledMaxUs;
  out.anaMaxUs = perfAcc.anaMaxUs;
  if (reset) perfAcc = {};
  portEXIT_CRITICAL(&perfMux);
  uint32_t d = perfDrdy, f = perfFrames;
  out.drdy = d - perfDrdyBase;
  out.frames = f - perfFramesBase;
  if (reset) { perfDrdyBase = d; perfFramesBase = f; }
  // ESP-IDF FreeRTOS reports the high-water mark in bytes (StackType_t is uint8_t in its port).
  out.stackFreeBytes = uxTaskGetStackHighWaterMark(taskH);
}

uint8_t statusByte(const Reading &r) {
  if (!r.valid) return 0;
  switch (r.state) {
    case SIG_GOOD: return ST_GOOD;
    case SIG_BAD:  return ST_BAD;
    case SIG_TRIP: return ST_TRIP;
    default:       return 0;
  }
}

}  // namespace pe

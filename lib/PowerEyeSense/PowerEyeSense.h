#pragma once
// PowerEye sensing module: ADS131M02 ADC + SSD1309 OLED + PCA9685 bi-color LEDs.
// One FreeRTOS task on core 0 owns the ADC, the I2C bus, the OLED and the LEDs, so the
// radio code on core 1 never blocks on them. Call pe::begin() once, then read pe::latest().
#include <Arduino.h>

namespace pe {

enum SigState : uint8_t { SIG_NO_INPUT = 0, SIG_GOOD, SIG_BAD, SIG_TRIP };
enum LinkState : uint8_t { LINK_NONE = 0, LINK_SEARCH, LINK_OK, LINK_FAULT };

// ST_BAD is reserved for clipping and the sensor's design-current limit.
enum : uint8_t { ST_GOOD = 1, ST_BAD = 2, ST_TRIP = 4, ST_BATT = 8 /* reserved: no battery sense wired */ };

struct Reading {
  bool     valid;      // false until the first full measurement window
  bool     adcOk;      // false while the ADC is not answering
  SigState state;
  float    vEvmMv;     // measured RMS at the AMC3330EVM input (mV)
  float    iEvmMv;     // measured RMS at the AMC3301EVM input (mV)
  float    vLine;      // line-equivalent volts RMS  (EVM input x 499, mains-build divider)
  float    iLine;      // line-equivalent amps RMS   (EVM input / 2 mOhm shunt)
  bool     frequencyValid;
  bool     voltageThdValid;
  bool     currentThdValid;
  float    frequencyHz;
  float    voltageThdPct;
  float    currentThdPct;
  uint32_t seq;        // increments every window
  uint32_t ageMs;      // time since this reading was made
};

void begin();                       // start the sense task (safe to call once)
void setNodeId(uint8_t id);          // show the node ID on the OLED
bool latest(Reading &out);          // copy of the newest reading; false if none yet
void setLink(LinkState s);          // drives LED 2
uint8_t statusByte(const Reading &r);

// Performance instrumentation of the sense task (read from another task, e.g. loop()).
// All values cover the time since the previous perfSnapshot(..., true) call. Times are microseconds
// of wall-clock time (so they include any preemption of the sense task by higher-priority work).
struct PerfStats {
  bool     running;        // false if begin() has not been called (all other fields are 0)
  uint64_t busyUs;         // time awake: from a DRDY/timeout wake to going back to wait, summed
  uint32_t maxUs;          // longest single awake stretch (the window-finish stretch incl. OLED counts as one)
  uint32_t drdy;           // DRDY interrupts
  uint32_t frames;         // ADC frames actually read
  uint32_t anaMaxUs;       // worst waveform analysis (frequency + THD fit) per window
  uint32_t rmsMaxUs;       // worst RMS/statistics compute at the end of a window
  uint32_t oledMaxUs;      // worst drawRows()
  uint32_t ledMaxUs;       // worst ledTick()
  uint32_t stackFreeBytes; // uxTaskGetStackHighWaterMark of the sense task (lifetime minimum free)
};
// Single caller only (the drdy/frames baselines are kept inside). reset=true starts a new window.
void perfSnapshot(PerfStats &out, bool reset);

}  // namespace pe

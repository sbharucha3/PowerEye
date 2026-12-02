#pragma once
// Performance instrumentation: one machine-parseable "PERF,key=value,..." line every 10 s.
// Shared by lora_star (define PERF_LORA_STAR before including) and node_standalone.
// Header-only / single translation unit: everything is static. Purely observational, no behaviour changes.
//
// Threading: loop-side counters are only touched by the Arduino loop task (core 1). Web-task counters
// (hub, core 0) and sense-task counters (core 0, in PowerEyeSense) are guarded by a portMUX / single-writer
// volatile counters. Nothing is printed from an ISR or from the sense/web tasks.
#include <Arduino.h>
#include <PowerEyeSense.h>
#include "esp_timer.h"
#include "esp_heap_caps.h"

#define PERF_PERIOD_US 10000000LL

static bool      perfEnabled = true;          // periodic print on/off ("perf on" / "perf off")
static int64_t   perfWinStartUs = 0;

// ---- loop() busy time (excludes the trailing delay(1) idle) ----
static int64_t   perfLoopT0 = 0;
static uint64_t  perfLoopBusyUs = 0;
static uint32_t  perfLoopMaxUs = 0;
static inline void perfLoopBegin() { perfLoopT0 = esp_timer_get_time(); }
static inline void perfLoopEnd() {
  uint32_t d = (uint32_t)(esp_timer_get_time() - perfLoopT0);
  perfLoopBusyUs += d;
  if (d > perfLoopMaxUs) perfLoopMaxUs = d;
}

// ---- web task (hub): time inside server.handleClient(), written by the web task, read by loop() ----
static TaskHandle_t perfWebTaskH = nullptr;
static portMUX_TYPE perfWebMux = portMUX_INITIALIZER_UNLOCKED;
static uint64_t  perfWebBusyUs = 0;
static uint32_t  perfWebMaxUs = 0;
static inline void perfWebAdd(int64_t t0) {
  uint32_t d = (uint32_t)(esp_timer_get_time() - t0);
  portENTER_CRITICAL(&perfWebMux);
  perfWebBusyUs += d;
  if (d > perfWebMaxUs) perfWebMaxUs = d;
  portEXIT_CRITICAL(&perfWebMux);
}

#ifdef PERF_LORA_STAR
// ---- radio (loop task only: radioTx / radioRead are only called from loop()) ----
struct PerfRadio {
  uint32_t txPkts, txBytes, txErr, rxPkts, rxBytes, rxBad;
  uint64_t txAirUs, rxAirUs;
};
static PerfRadio perfRadio = {};

// ---- hub delivery latency / cycle durations (loop task only) ----
struct PerfHub {
  uint32_t latN, cycN, ooT, skipN;
  int64_t  latSumMs, latMaxMs;
  uint64_t cycSumMs;
  uint32_t cycMaxMs;
};
static PerfHub perfHub = {};
static inline void perfLatency(int64_t ms) {
  perfHub.latN++;
  perfHub.latSumMs += ms;
  if (ms > perfHub.latMaxMs) perfHub.latMaxMs = ms;
}
static inline void perfSkipped(uint32_t n) { perfHub.skipN += n; }
static inline void perfCycle(uint32_t ms, bool outOfTime) {
  perfHub.cycN++;
  perfHub.cycSumMs += ms;
  if (ms > perfHub.cycMaxMs) perfHub.cycMaxMs = ms;
  if (outOfTime) perfHub.ooT++;
}
#endif

// Append "key=value" (leading comma) to buf
static void perfAdd(char* buf, size_t cap, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
static void perfAdd(char* buf, size_t cap, const char* fmt, ...) {
  size_t n = strlen(buf);
  if (n >= cap - 1) return;
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf + n, cap - n, fmt, ap);
  va_end(ap);
}

// Print one PERF line and start a new window. `role` = "hub" | "node" | "standalone";
// `id` < 0 omits the id key. `hasRadio`/`isHubRole` select the radio / hub fields.
static void perfEmit(const char* role, int id, bool hasRadio, bool isHubRole) {
  int64_t nowUs = esp_timer_get_time();
  uint32_t winMs = (uint32_t)((nowUs - perfWinStartUs) / 1000);
  if (winMs == 0) winMs = 1;
  double winUs = (double)(nowUs - perfWinStartUs);
  if (winUs < 1) winUs = 1;

  char b[720];
  b[0] = 0;
  perfAdd(b, sizeof b, "PERF,role=%s", role);
  if (id >= 0) perfAdd(b, sizeof b, ",id=%d", id);
  perfAdd(b, sizeof b, ",up_s=%lu,win_ms=%lu", (unsigned long)(nowUs / 1000000), (unsigned long)winMs);

  perfAdd(b, sizeof b, ",loop_busy_pct=%.1f,loop_max_us=%lu",
          perfLoopBusyUs * 100.0 / winUs, (unsigned long)perfLoopMaxUs);
#ifdef PERF_LORA_STAR
  // loop_busy includes radio.transmit(), which blocks for the whole TX airtime. loop_cpu removes that wait.
  {
    double cpuUs = (double)perfLoopBusyUs - (double)perfRadio.txAirUs;
    if (cpuUs < 0) cpuUs = 0;
    perfAdd(b, sizeof b, ",loop_cpu_pct=%.1f", cpuUs * 100.0 / winUs);
  }
#endif

  pe::PerfStats ps;
  pe::perfSnapshot(ps, true);
  if (ps.running) {
    uint32_t miss = ps.drdy > ps.frames ? ps.drdy - ps.frames : 0;
    perfAdd(b, sizeof b, ",sense_busy_pct=%.1f,sense_max_us=%lu,adc_drdy=%lu,adc_frames=%lu,adc_miss=%lu"
                         ",rms_us_max=%lu,oled_us_max=%lu,led_us_max=%lu,ana_us_max=%lu",
            ps.busyUs * 100.0 / winUs, (unsigned long)ps.maxUs, (unsigned long)ps.drdy,
            (unsigned long)ps.frames, (unsigned long)miss, (unsigned long)ps.rmsMaxUs,
            (unsigned long)ps.oledMaxUs, (unsigned long)ps.ledMaxUs, (unsigned long)ps.anaMaxUs);
  }

  if (perfWebTaskH) {
    uint64_t wb; uint32_t wm;
    portENTER_CRITICAL(&perfWebMux);
    wb = perfWebBusyUs; wm = perfWebMaxUs;
    perfWebBusyUs = 0; perfWebMaxUs = 0;
    portEXIT_CRITICAL(&perfWebMux);
    perfAdd(b, sizeof b, ",web_busy_pct=%.1f,web_max_us=%lu", wb * 100.0 / winUs, (unsigned long)wm);
  }

  perfAdd(b, sizeof b, ",heap=%lu,heap_min=%lu,heap_blk=%lu",
          (unsigned long)ESP.getFreeHeap(), (unsigned long)ESP.getMinFreeHeap(),
          (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  if (psramFound()) perfAdd(b, sizeof b, ",psram=%lu", (unsigned long)ESP.getFreePsram());

  // ESP-IDF FreeRTOS: uxTaskGetStackHighWaterMark already returns BYTES (StackType_t is uint8_t), no scaling.
  perfAdd(b, sizeof b, ",stk_loop=%lu", (unsigned long)uxTaskGetStackHighWaterMark(NULL));
  if (ps.running) perfAdd(b, sizeof b, ",stk_sense=%lu", (unsigned long)ps.stackFreeBytes);
  if (perfWebTaskH) perfAdd(b, sizeof b, ",stk_web=%lu", (unsigned long)uxTaskGetStackHighWaterMark(perfWebTaskH));

#ifdef PERF_LORA_STAR
  if (hasRadio) {
    const PerfRadio& r = perfRadio;
    perfAdd(b, sizeof b, ",tx_pkts=%lu,tx_bytes=%lu,tx_air_ms=%lu,tx_err=%lu,rx_pkts=%lu,rx_bytes=%lu,rx_air_ms=%lu,rx_bad=%lu",
            (unsigned long)r.txPkts, (unsigned long)r.txBytes, (unsigned long)(r.txAirUs / 1000), (unsigned long)r.txErr,
            (unsigned long)r.rxPkts, (unsigned long)r.rxBytes, (unsigned long)(r.rxAirUs / 1000), (unsigned long)r.rxBad);
  }
  if (isHubRole) {
    const PerfHub& h = perfHub;
    perfAdd(b, sizeof b, ",lat_n=%lu,lat_avg_ms=%ld,lat_max_ms=%ld,cyc_n=%lu,cyc_avg_ms=%lu,cyc_max_ms=%lu,ooT=%lu,skip_n=%lu",
            (unsigned long)h.latN, h.latN ? (long)(h.latSumMs / (int64_t)h.latN) : 0L, (long)h.latMaxMs,
            (unsigned long)h.cycN, h.cycN ? (unsigned long)(h.cycSumMs / h.cycN) : 0UL,
            (unsigned long)h.cycMaxMs, (unsigned long)h.ooT, (unsigned long)h.skipN);
    perfHub = {};
  }
  perfRadio = {};
#else
  (void)hasRadio; (void)isHubRole;
#endif

  Serial.println(b);

  perfLoopBusyUs = 0;
  perfLoopMaxUs = 0;
  perfWinStartUs = nowUs;
}

// True when the 10 s window is over and periodic printing is on
static inline bool perfDue() {
  return perfEnabled && (esp_timer_get_time() - perfWinStartUs) >= PERF_PERIOD_US;
}

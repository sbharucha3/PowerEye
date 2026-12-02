#pragma once
// ============================================================================
//  Node-side hold ("send-on-delta") logic. Pure C++ (no Arduino): tested natively.
//
//  A hold run relative to a base sample B covers seqs F..F+k-1 (F = haveSeq+1) such that for every covered s:
//    status(s) == status(B); |V(s)-V(B)| <= dv; |I(s)-I(B)| <= di; |wholeC(s)-wholeC(B)| <= dt;
//    frequency within df and both THDs within dthd (n/a only matches n/a);
//    |tLocal(s) - tLocal(B) - (s-B)*SAMPLE_MS| <= SAMPLE_MS/4   (a clock realign breaks the run)
//  Always compared against B (not chained), so the error stays within the deadband.
//
//  B is normally haveSeq (the hub's contig). After a hold the hub's value for contig is the *base's*, not that
//  sample's own, so comparing against contig's actual value would let error accumulate across runs. The node
//  therefore remembers the last hold (HoldAnchor) and keeps using the same base while haveSeq sits inside it.
// ============================================================================
#include <stdint.h>
#include <stdlib.h>
#include <math.h>
#include "config.h"
#include "sample.h"

struct HoldBands { int dv, di, dt, df, dthd; };
inline HoldBands holdBandsDefault() { return HoldBands{HOLD_DV_CV, HOLD_DI_CA, HOLD_DT_C, HOLD_DF_CHZ, HOLD_DTHD_CPCT}; }

// Optional value (SENSOR_NA = not available): n/a matches only n/a, otherwise within the band
inline bool optWithin(uint16_t a, uint16_t b, int band) {
  if (a == SENSOR_NA || b == SENSOR_NA) return a == b;
  return abs((int)a - (int)b) <= band;
}

// Whole degrees as sent on the wire (rounded, clamped)
inline int wholeDegrees(int16_t temp_cC) {
  long t = lroundf(temp_cC / 100.0f);
  if (t < -128) t = -128;
  if (t > 127) t = 127;
  return (int)t;
}

inline bool holdMatches(const Stored& base, const Stored& s, uint16_t dist, const HoldBands& b) {
  if (s.d.status != base.d.status) return false;
  if (abs((int)s.d.voltage_cV - (int)base.d.voltage_cV) > b.dv) return false;
  if (abs((int)s.d.current_cA - (int)base.d.current_cA) > b.di) return false;
  if (abs(wholeDegrees(s.d.temp_cC) - wholeDegrees(base.d.temp_cC)) > b.dt) return false;
  if (!optWithin(s.d.frequency_cHz, base.d.frequency_cHz, b.df)) return false;
  if (!optWithin(s.d.voltageThd_cPct, base.d.voltageThd_cPct, b.dthd)) return false;
  if (!optWithin(s.d.currentThd_cPct, base.d.currentThd_cPct, b.dthd)) return false;
  int64_t dtMs = (int32_t)(s.tLocalMs - base.tLocalMs);
  int64_t err = dtMs - (int64_t)dist * SAMPLE_MS;
  return llabs(err) <= SAMPLE_MS / 4;
}

// Longest run (0..maxLen, max 255) of consecutive samples firstSeq, firstSeq+1, ... that hold relative to
// `base` (whose seq is baseSeq). get(seq) returns const Stored* or nullptr when the ring lacks that seq.
template <class Get>
uint8_t holdRunLength(const Stored& base, uint16_t baseSeq, uint16_t firstSeq, unsigned maxLen,
                      const HoldBands& b, Get get) {
  if (maxLen > 255) maxLen = 255;
  unsigned k = 0;
  while (k < maxLen) {
    uint16_t s = (uint16_t)(firstSeq + k);
    const Stored* st = get(s);
    if (!st || !holdMatches(base, *st, (uint16_t)(s - baseSeq), b)) break;
    k++;
  }
  return (uint8_t)k;
}

// KEY: do not remove or change without asking Tomas (hardware lead). Without the anchor, repeated holds drift: each run would compare
// against the previous held value instead of the real sample.
struct HoldAnchor {
  bool     valid = false;
  uint16_t seq = 0;        // base sample the hub's held values come from
  uint16_t end = 0;        // last seq covered by holds from that base
  void clear() { valid = false; }
  void set(uint16_t s, uint16_t e) { valid = true; seq = s; end = e; }
};

// Decide the base for this poll. Returns false (and forgets the anchor) when holding is not allowed.
inline bool holdBase(HoldAnchor& a, bool allowed, uint16_t haveSeq, uint16_t& baseSeq) {
  if (!allowed) { a.clear(); return false; }
  baseSeq = haveSeq;
  if (a.valid) {
    uint16_t d = haveSeq - a.seq;
    if (d >= 1 && d <= (uint16_t)(a.end - a.seq)) baseSeq = a.seq;   // hub holds the anchor's value here
    else if (d != 0) a.clear();                                      // contig moved past the run: anchor is stale
  }
  return true;
}

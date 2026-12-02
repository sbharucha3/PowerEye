#pragma once
// ============================================================================
//  Over-the-air wire format v2: explicit little-endian byte serialization.
//  Pure C++ (no Arduino), so it is unit-tested natively: `pio test -e native`.
//
//  POLL (hub -> node), 10..24 bytes
//    type u8 (PKT_POLL2) | net u8 | id u8 | flags u8 | cycle u16 (logs; tools/link_debug matches node polls to hub cycles by it)
//    | netMs u32 (hub network clock)
//    | haveSeq u16            only if !POLL_FLAG_FRESH
//    | haveMask u64           only if POLL_FLAG_MASK (haveMask != 0)
//    | cmd u8, cmdSeq u8, cmdArg i16   only if POLL_FLAG_CMD (a command is attached)
//    POLL_FLAG_HOLD_OK adds no bytes (never together with FRESH or MASK): the node may answer with a hold.
//    Sizes: 10 fresh, 12 typical, 20 with mask, +4 with command, 24 max (12 B costs the same airtime as 11 B).
//    LIMIT: netMs is hub uptime + 1 h truncated to 32 bits, so it wraps after
//    ~49.7 days minus 1 h (~48 days) of continuous hub uptime. Reboot the hub
//    before then (nodes would otherwise jump their clock by 2^32 ms).
//
//  REPLY (node -> hub, type 0xD5), 13 + 15*count bytes (count 0..MAX_PER_REPLY, derived from length)
//    type u8 (PKT_REPLY2) | net u8 | id u8 | bootId u16 | newestSeq u16 | buffered u16
//    | pollRssi i8 | pollSnr4 i8 | chipTempC i8 | radioResets u8
//    then per sample (15 B): seqBack u8 (newestSeq - seq, uint16 arithmetic)
//    | age20 u16 (age in 20 ms units, rounded, saturating) | voltage_cV u16
//    | current_cA i16 | frequency_cHz u16 | voltageThd_cPct u16 | currentThd_cPct u16 (0xFFFF = n/a)
//    | tempC i8 (whole degrees, rounded, clamped) | status u8
//    power_dW is NOT sent: the hub rebuilds it as lround(voltage_cV*current_cA/1000),
//    i.e. apparent power V*A (what the node computed anyway), rounded to 0.1 W.
//    Temperature resolution is 1 C and age resolution 20 ms (hub grid-snaps within 250 ms).
//    Samples with seqBack > 255 cannot be encoded; the node skips them.
//
//  REPLY WITH HOLD (type PKT_REPLY2_HOLD 0xD6), 14 + 15*count bytes
//    the same 13-byte header, then holdLen u8 (1..255), then 0..MAX_PER_REPLY samples as above.
//    Meaning: samples haveSeq+1 .. haveSeq+holdLen (haveSeq = what the poll carried; the hub checks it is still
//    its contig) hold the same values as the reference sample (see hold.h for the exact rule). The reference
//    is implicit. A reply without a hold is a plain 0xD5 reply.
// ============================================================================
#include <stdint.h>
#include <string.h>
#include <math.h>
#include "config.h"
#include "protocol.h"
#include "hold.h"

static_assert(BACKFILL_WINDOW + MAX_PER_REPLY < 255, "seqBack is one byte");
static_assert((long)BUFFER_SAMPLES * SAMPLE_MS / 20 < 65535, "backfilled ages must fit age20 without saturating");

#define POLL_MAX_BYTES    24
#define REPLY_HDR_BYTES   13
// KEY: do not remove or change without asking Tomas (hardware lead). Hub and every node must run the same SAMPLE_BYTES / reply types
// (protocol.h); change both together and reflash ALL boards.
#define SAMPLE_BYTES      15
#define HOLD_BYTES        1    // holdLen, present only in PKT_REPLY2_HOLD
#define REPLY_MAX_BYTES   (REPLY_HDR_BYTES + (HOLD_ENABLE ? HOLD_BYTES : 0) + MAX_PER_REPLY * SAMPLE_BYTES)

struct PollMsg {
  uint8_t  id = 0, flags = 0;
  uint16_t cycle = 0;
  int64_t  netMs = 0;          // only the low 32 bits go on air
  uint16_t haveSeq = 0;
  uint64_t haveMask = 0;
  uint8_t  cmd = CMD_NONE, cmdSeq = 0;
  int16_t  cmdArg = 0;
};

struct ReplySample {
  uint16_t   seq;
  uint32_t   ageMs;
  SensorData d;
};

struct ReplyMsg {
  uint8_t  id = 0;
  uint16_t bootId = 0, newestSeq = 0, buffered = 0;
  int8_t   pollRssi = 0, pollSnr4 = 0, chipTempC = 0;
  uint8_t  radioResets = 0;
  uint8_t  holdLen = 0;        // 0 = no hold (type 0xD5); 1..255 = PKT_REPLY2_HOLD
  uint8_t  count = 0;
  ReplySample smp[MAX_PER_REPLY];
};

namespace codec_detail {
inline void put8(uint8_t*& p, uint8_t v)  { *p++ = v; }
inline void put16(uint8_t*& p, uint16_t v) { *p++ = (uint8_t)v; *p++ = (uint8_t)(v >> 8); }
inline void put32(uint8_t*& p, uint32_t v) { put16(p, (uint16_t)v); put16(p, (uint16_t)(v >> 16)); }
inline void put64(uint8_t*& p, uint64_t v) { put32(p, (uint32_t)v); put32(p, (uint32_t)(v >> 32)); }
inline uint8_t  get8(const uint8_t*& p)  { return *p++; }
inline uint16_t get16(const uint8_t*& p) { uint16_t v = p[0] | (uint16_t)(p[1] << 8); p += 2; return v; }
inline uint32_t get32(const uint8_t*& p) { uint32_t lo = get16(p); return lo | ((uint32_t)get16(p) << 16); }
inline uint64_t get64(const uint8_t*& p) { uint64_t lo = get32(p); return lo | ((uint64_t)get32(p) << 32); }
}

inline size_t encodePoll(const PollMsg& m, uint8_t* out) {
  using namespace codec_detail;
  bool fresh = m.flags & POLL_FLAG_FRESH;
  uint8_t flags = m.flags & POLL_FLAG_FRESH;
  if (!fresh && m.haveMask != 0) flags |= POLL_FLAG_MASK;
  if (!fresh && m.haveMask == 0 && (m.flags & POLL_FLAG_HOLD_OK)) flags |= POLL_FLAG_HOLD_OK;
  if (m.cmd != CMD_NONE)         flags |= POLL_FLAG_CMD;
  uint8_t* p = out;
  put8(p, PKT_POLL2); put8(p, NET_ID); put8(p, m.id); put8(p, flags); put16(p, m.cycle);
  put32(p, (uint32_t)m.netMs);
  if (!fresh)                    put16(p, m.haveSeq);
  if (flags & POLL_FLAG_MASK)    put64(p, m.haveMask);
  if (flags & POLL_FLAG_CMD)     { put8(p, m.cmd); put8(p, m.cmdSeq); put16(p, (uint16_t)m.cmdArg); }
  return (size_t)(p - out);
}

inline bool decodePoll(const uint8_t* buf, size_t len, PollMsg& m) {
  using namespace codec_detail;
  if (len < 10 || len > POLL_MAX_BYTES) return false;
  const uint8_t* p = buf;
  if (get8(p) != PKT_POLL2 || get8(p) != NET_ID) return false;
  PollMsg r;
  r.id = get8(p); r.flags = get8(p); r.cycle = get16(p);
  r.netMs = (int64_t)get32(p);
  uint8_t known = POLL_FLAG_FRESH | POLL_FLAG_MASK | POLL_FLAG_CMD | POLL_FLAG_HOLD_OK;
  if (r.flags & ~known) return false;
  bool fresh = r.flags & POLL_FLAG_FRESH;
  if (fresh && (r.flags & POLL_FLAG_MASK)) return false;
  if ((r.flags & POLL_FLAG_HOLD_OK) && (fresh || (r.flags & POLL_FLAG_MASK))) return false;
  size_t need = 10 + (fresh ? 0 : 2) + ((r.flags & POLL_FLAG_MASK) ? 8 : 0) + ((r.flags & POLL_FLAG_CMD) ? 4 : 0);
  if (len != need) return false;
  if (!fresh) r.haveSeq = get16(p);
  if (r.flags & POLL_FLAG_MASK) { r.haveMask = get64(p); if (r.haveMask == 0) return false; }
  if (r.flags & POLL_FLAG_CMD) {
    r.cmd = get8(p); r.cmdSeq = get8(p); r.cmdArg = (int16_t)get16(p);
    if (r.cmd == CMD_NONE) return false;
  }
  m = r;
  return true;
}

// A sample can only be sent if its seqBack fits in one byte (the node skips others).
inline bool replySampleFits(uint16_t newestSeq, uint16_t seq) {
  return (uint16_t)(newestSeq - seq) <= 255;
}

inline size_t encodeReply(const ReplyMsg& m, uint8_t* out) {
  using namespace codec_detail;
  uint8_t n = m.count > MAX_PER_REPLY ? MAX_PER_REPLY : m.count;
  uint8_t* p = out;
  put8(p, m.holdLen ? PKT_REPLY2_HOLD : PKT_REPLY2); put8(p, NET_ID); put8(p, m.id);
  put16(p, m.bootId); put16(p, m.newestSeq); put16(p, m.buffered);
  put8(p, (uint8_t)m.pollRssi); put8(p, (uint8_t)m.pollSnr4); put8(p, (uint8_t)m.chipTempC);
  put8(p, m.radioResets);
  if (m.holdLen) put8(p, m.holdLen);
  for (uint8_t i = 0; i < n; i++) {
    const ReplySample& s = m.smp[i];
    uint16_t back = (uint16_t)(m.newestSeq - s.seq);
    uint64_t a20 = ((uint64_t)s.ageMs + 10) / 20;
    int t = wholeDegrees(s.d.temp_cC);
    put8(p, (uint8_t)(back > 255 ? 255 : back));
    put16(p, a20 > 65535 ? 65535 : (uint16_t)a20);
    put16(p, s.d.voltage_cV);
    put16(p, (uint16_t)s.d.current_cA);
    put16(p, s.d.frequency_cHz); put16(p, s.d.voltageThd_cPct); put16(p, s.d.currentThd_cPct);
    put8(p, (uint8_t)(int8_t)t);
    put8(p, s.d.status);
  }
  return (size_t)(p - out);
}

inline bool decodeReply(const uint8_t* buf, size_t len, ReplyMsg& m) {
  using namespace codec_detail;
  if (len < REPLY_HDR_BYTES) return false;
  const uint8_t* p = buf;
  uint8_t type = get8(p);
  if (type != PKT_REPLY2 && type != PKT_REPLY2_HOLD) return false;
  bool hasHold = type == PKT_REPLY2_HOLD;
  size_t hdr = REPLY_HDR_BYTES + (hasHold ? HOLD_BYTES : 0);
  if (len < hdr || (len - hdr) % SAMPLE_BYTES != 0) return false;
  size_t n = (len - hdr) / SAMPLE_BYTES;
  if (n > MAX_PER_REPLY) return false;
  if (get8(p) != NET_ID) return false;
  ReplyMsg r;
  r.id = get8(p); r.bootId = get16(p); r.newestSeq = get16(p); r.buffered = get16(p);
  r.pollRssi = (int8_t)get8(p); r.pollSnr4 = (int8_t)get8(p); r.chipTempC = (int8_t)get8(p);
  r.radioResets = get8(p);
  if (hasHold) { r.holdLen = get8(p); if (r.holdLen == 0) return false; }
  r.count = (uint8_t)n;
  for (size_t i = 0; i < n; i++) {
    ReplySample& s = r.smp[i];
    s.seq = (uint16_t)(r.newestSeq - get8(p));
    s.ageMs = (uint32_t)get16(p) * 20u;
    s.d.voltage_cV = get16(p);
    s.d.current_cA = (int16_t)get16(p);
    s.d.frequency_cHz = get16(p); s.d.voltageThd_cPct = get16(p); s.d.currentThd_cPct = get16(p);
    s.d.temp_cC = (int16_t)((int8_t)get8(p) * 100);
    s.d.status = get8(p);
    s.d.power_dW = (int32_t)lround((double)s.d.voltage_cV * s.d.current_cA / 1000.0);
  }
  m = r;
  return true;
}

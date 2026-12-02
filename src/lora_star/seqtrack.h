#pragma once
// ============================================================================
//  Hub-side per-node sequence tracking. Pure C++ (no Arduino): tested natively.
//
//  SeqTrack  : the receive window (contig + 64-bit mask) that drives backfill.
//  RefRing   : the last BACKFILL_WINDOW accepted samples (value + network time),
//              so the hub knows the value/time of its `contig` sample.
//  HubHold   : per-node hold ("send-on-delta") state: arming a poll with
//              POLL_FLAG_HOLD_OK and applying a hold reply.
// ============================================================================
#include <stdint.h>
#include <stdlib.h>
#include "config.h"
#include "sample.h"

// Snap a reconstructed network time to the shared sampling grid (synced nodes land exactly on it).
inline int64_t snapGrid(int64_t tNet) {
  int64_t grid = ((tNet + SAMPLE_MS / 2) / SAMPLE_MS) * SAMPLE_MS;
  return llabs(tNet - grid) < 250 ? grid : tNet;
}

struct SeqTrack {
  uint16_t contig = 0;      // every sample up to here received (or given up on)
  uint64_t mask = 0;        // bit i = sample contig+1+i received (bit 0 is always 0: contig+1 is missing by definition)
  uint32_t lost = 0;        // samples given up on

  // Record that a sample arrived. Returns false if the hub already had it.
  bool accept(uint16_t seq) {
    uint16_t d = seq - contig;                   // 1 = the next sample expected
    if (d == 0 || d >= 32768) return false;      // already have it (or older)
    d -= 1;
    if (d >= BACKFILL_WINDOW) {                  // too far ahead: give up on the oldest gaps
      uint16_t shift = d - (BACKFILL_WINDOW - 1);
      for (uint16_t i = 0; i < shift; i++) {
        if (!(mask & 1ULL)) lost++;
        mask >>= 1;
        contig++;
      }
      d = BACKFILL_WINDOW - 1;
    }
    if ((mask >> d) & 1ULL) return false;        // duplicate
    mask |= (1ULL << d);
    while (mask & 1ULL) { mask >>= 1; contig++; }
    return true;
  }

  // Samples the node has that the hub still lacks
  uint16_t backlog(uint16_t newestSeq) const {
    uint16_t span = newestSeq - contig;
    if (span >= 32768) return 0;
    int have = __builtin_popcountll(mask);
    return span > have ? span - have : 0;
  }
};

struct RefEntry {
  int64_t    tNet;
  SensorData d;
  uint16_t   seq;
  uint8_t    valid;
};

struct RefRing {
  RefEntry e[BACKFILL_WINDOW];
  RefRing() { clear(); }
  void clear() { for (auto& x : e) x.valid = 0; }
  void put(uint16_t seq, int64_t tNet, const SensorData& d) {
    RefEntry& x = e[seq % BACKFILL_WINDOW];
    x.seq = seq; x.tNet = tNet; x.d = d; x.valid = 1;
  }
  const RefEntry* find(uint16_t seq) const {
    const RefEntry& x = e[seq % BACKFILL_WINDOW];
    return (x.valid && x.seq == seq) ? &x : nullptr;
  }
};

// Network time the hub assigns to the i-th held sample after a reference sample at tRef
inline int64_t holdTime(int64_t tRef, uint16_t i) { return snapGrid(tRef + (int64_t)i * SAMPLE_MS); }

struct HubHold {
  RefRing  ring;
  bool     refValid = false;   // the last poll sent carried HOLD_OK ...
  uint16_t refSeq = 0;         // ... with haveSeq = this
  uint32_t rejected = 0;       // hold parts ignored (stale reference)

  void reset() { ring.clear(); refValid = false; }

  // Call for every poll sent. Returns true if the poll may carry POLL_FLAG_HOLD_OK: the hub is tracking the
  // node, has no gaps, and knows the value and time of its contig sample (the implicit reference).
  bool armPoll(const SeqTrack& sq, bool tracking) {
    refValid = false;
    if (!HOLD_ENABLE || !tracking || sq.mask != 0 || !ring.find(sq.contig)) return false;
    refValid = true;
    refSeq = sq.contig;
    return true;
  }

  // Accept a sample received normally.
  bool acceptSample(SeqTrack& sq, uint16_t seq, int64_t tNet, const SensorData& d) {
    if (!sq.accept(seq)) return false;
    ring.put(seq, tNet, d);
    return true;
  }

  // Apply a hold of k samples (contig+1..contig+k, same values as contig) from a reply whose newest sample is
  // newestSeq. `timely` = this reply answers the poll in flight for this node. Returns k if applied, else 0
  // (counted in `rejected`). On success: firstSeq, tRef and dRef describe the run; the i-th held sample (i=1..k)
  // has seq firstSeq+i-1, time holdTime(tRef, i) and value dRef.
  uint8_t acceptHold(SeqTrack& sq, uint16_t newestSeq, uint8_t k, bool timely,
                     uint16_t& firstSeq, int64_t& tRef, SensorData& dRef) {
    if (k == 0) return 0;
    const RefEntry* ref = ring.find(sq.contig);
    uint16_t room = newestSeq - sq.contig;
    bool ok = HOLD_ENABLE && timely && refValid && refSeq == sq.contig && sq.mask == 0 && ref &&
              room < 32768 && k <= room;
    refValid = false;                            // one hold per poll
    if (!ok) { rejected++; return 0; }
    firstSeq = sq.contig + 1;
    tRef = ref->tNet;
    dRef = ref->d;                               // copy: put() below may overwrite the slot
    for (uint16_t i = 1; i <= k; i++) {
      uint16_t seq = sq.contig + 1;
      sq.accept(seq);                            // in order, never a gap
      ring.put(seq, holdTime(tRef, i), dRef);
    }
    return k;
  }
};

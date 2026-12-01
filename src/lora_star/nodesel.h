#pragma once
// ============================================================================
//  Node reply selection (which seqs to send, and whether to send a hold).
//  Pure C++ (no Arduino): tested natively and used by node.ino.
// ============================================================================
#include "codec.h"
#include "hold.h"

struct ReplyPlan {
  uint8_t  holdLen = 0;                 // samples haveSeq+1..haveSeq+holdLen are covered by the hold
  uint8_t  n = 0;                       // regular samples
  uint8_t  nBackfill = 0;               // of those, not the newest
  uint16_t seq[MAX_PER_REPLY];
  uint16_t backlog = 0;                 // samples the hub still lacks after this reply
};

// get(seq) -> const Stored* (nullptr if not in the ring). Ring holds oldestSeq..newestSeq (ringCount samples).
template <class Get>
ReplyPlan planReply(bool fresh, bool holdOk, uint16_t haveSeq, uint64_t haveMask,
                    uint16_t oldestSeq, uint16_t newestSeq, uint32_t ringCount,
                    HoldAnchor& anchor, const HoldBands& bands, Get get) {
  ReplyPlan P;
  uint16_t base = 0;
  bool canHold = holdBase(anchor, HOLD_ENABLE && holdOk && !fresh, haveSeq, base);
  if (ringCount == 0) return P;

  if (canHold) {
    const Stored* b = get(base);       // a base that left the ring just means no hold this time
    if (b) {
      P.holdLen = holdRunLength(*b, base, (uint16_t)(haveSeq + 1), 255, bands, get);
      if (P.holdLen) anchor.set(base, (uint16_t)(haveSeq + P.holdLen));
    }
  }

  // Does the hub already have sample s? (held samples count as had)
  auto hubHas = [&](uint16_t s) -> bool {
    if (fresh) return false;
    uint16_t d = s - haveSeq;
    if (d == 0 || d >= 32768) return true;
    if (d <= P.holdLen) return true;
    d -= 1;
    if (d < 64) return (haveMask >> d) & 1ULL;
    return false;
  };
  auto add = [&](uint16_t s) -> bool {
    if (!get(s) || P.n >= MAX_PER_REPLY) return false;
    if (!replySampleFits(newestSeq, s)) return false;
    P.seq[P.n++] = s;
    return true;
  };

  // 1) newest sample first, so the hub's live view never lags
  if (!hubHas(newestSeq)) add(newestSeq);

  // 2) then the oldest samples the hub is missing
  if (!fresh) {
    uint16_t start = haveSeq + 1 + P.holdLen;
    if ((uint16_t)(oldestSeq - start) < 32768) start = oldestSeq;   // already overwritten
    uint16_t span = newestSeq - start;
    if (span < 32768) {
      for (uint16_t k = 0; k < span; k++) {
        uint16_t s = start + k;
        if (hubHas(s)) continue;
        P.backlog++;
        if (P.n < MAX_PER_REPLY && add(s)) P.nBackfill++;
      }
    }
  }
  if (P.backlog >= P.nBackfill) P.backlog -= P.nBackfill;
  return P;
}

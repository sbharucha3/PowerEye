#pragma once
// ============================================================================
//  Hub-side priority (adaptive) polling decisions. Pure C++ (no Arduino): tested natively.
//
//  A healthy, caught-up node is polled only every `healthyEvery`-th cycle (on its own phase, so healthy
//  nodes spread over the cycles); every node that matters is polled every cycle.
// ============================================================================
#include <stdint.h>

// status byte: bit0 good, bit1 bad, bit2 trip. Only exactly "good" counts as healthy.
#define POLL_STATUS_GOOD 0x01

struct PollSchedInput {
  uint8_t  healthyEvery;      // POLL_HEALTHY_EVERY (1 = poll every node every cycle)
  uint8_t  id;                // node id (phase offset)
  uint16_t cycle;             // current hub cycle number
  bool     tracking;          // hub has a sample history for the node
  uint8_t  failStreak;        // > 0: did not answer in its last polled cycle
  uint16_t backlog;           // samples the node still holds that the hub lacks
  uint8_t  status;            // status byte of the node's latest sample
  bool     statusChanged;     // status differed (from the previous latest) in the node's last reply
  bool     cmdPending;        // a command is queued for this node
  uint16_t cyclesSincePoll;   // cycles since the node was last polled (cycle - lastPolledCycle)
};

// True if the node is polled this cycle.
inline bool pollDue(const PollSchedInput& in) {
  if (in.healthyEvery <= 1) return true;
  if (!in.tracking) return true;
  if (in.failStreak > 0) return true;
  if (in.backlog > 0) return true;
  if (in.status != POLL_STATUS_GOOD) return true;
  if (in.statusChanged) return true;
  if (in.cmdPending) return true;
  if (in.cyclesSincePoll >= in.healthyEvery) return true;           // safety net
  return ((uint32_t)in.cycle + in.id) % in.healthyEvery == 0;       // healthy: own phase only
}

// ---- End-of-cycle bookkeeping ----

// A node counts as missed only if it was scheduled this cycle and did not answer.
inline bool pollMissed(bool scheduledThisCycle, bool answeredThisCycle) {
  return scheduledThisCycle && !answeredThisCycle;
}

// Silent-cycle counter for the hub radio watchdog. `knownScheduled` = known nodes scheduled this cycle,
// `answered` = replies received this cycle. Only a cycle with at least one poll and zero answers counts; a
// cycle with no polls leaves the counter alone. Returns true when a radio reset is due (counter is reset).
inline bool silentCycleStep(uint8_t& silentCycles, uint16_t knownScheduled, uint16_t answered, uint8_t limit) {
  if (knownScheduled == 0) return false;
  if (answered != 0) { silentCycles = 0; return false; }
  if (++silentCycles >= limit) { silentCycles = 0; return true; }
  return false;
}

// Smallest time t > `now` with t = phase (mod period). Used to start hub cycles at a fixed offset after the
// sampling grid (all in network ms; period > 0, 0 <= phase < period, now >= 0).
inline int64_t nextAlignedMs(int64_t now, int64_t period, int64_t phase) {
  int64_t k = (now - phase) / period;                // floor for now >= phase
  if (now < phase) k = -1;
  int64_t t = (k + 1) * period + phase;
  return t > now ? t : t + period;
}

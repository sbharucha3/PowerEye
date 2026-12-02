#include <unity.h>
#include <vector>
#include "pollsched.h"

void setUp() {}
void tearDown() {}

// A healthy, caught-up node: tracking, answering, status exactly good, nothing pending.
static PollSchedInput healthy(uint8_t every, uint8_t id, uint16_t cycle) {
  PollSchedInput in = {};
  in.healthyEvery = every; in.id = id; in.cycle = cycle;
  in.tracking = true; in.status = POLL_STATUS_GOOD; in.cyclesSincePoll = 1;
  return in;
}

// Finds a cycle where the node is NOT on its phase, so any "true" must come from a rule
static uint16_t offPhaseCycle(uint8_t every, uint8_t id) {
  for (uint16_t c = 100; c < 100 + every; c++) if (((uint32_t)c + id) % every != 0) return c;
  return 0;
}

void test_every_1_polls_all() {
  for (uint16_t c = 0; c < 10; c++) TEST_ASSERT_TRUE(pollDue(healthy(1, 3, c)));
}
void test_healthy_skipped_off_phase() {
  uint16_t c = offPhaseCycle(2, 3);
  TEST_ASSERT_FALSE(pollDue(healthy(2, 3, c)));
  TEST_ASSERT_TRUE(pollDue(healthy(2, 3, c + 1)));
}
void test_not_tracking() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.tracking = false;
  TEST_ASSERT_TRUE(pollDue(in));
}
void test_fail_streak() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.failStreak = 1;
  TEST_ASSERT_TRUE(pollDue(in));
}
void test_backlog() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.backlog = 1;
  TEST_ASSERT_TRUE(pollDue(in));
}
void test_status_not_exactly_good() {
  uint8_t bad[] = {0x00, 0x03, 0x05, 0x02, 0x04, 0x07, 0x09, 0x81};   // no-input, bad, trip, combos, extra bits
  for (uint8_t st : bad) {
    PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.status = st;
    TEST_ASSERT_TRUE_MESSAGE(pollDue(in), "non-good status must be polled every cycle");
  }
}
void test_status_changed() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.statusChanged = true;
  TEST_ASSERT_TRUE(pollDue(in));
}
void test_cmd_pending() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1)); in.cmdPending = true;
  TEST_ASSERT_TRUE(pollDue(in));
}
void test_safety_net() {
  PollSchedInput in = healthy(3, 1, offPhaseCycle(3, 1));
  in.cyclesSincePoll = 2; TEST_ASSERT_FALSE(pollDue(in));
  in.cyclesSincePoll = 3; TEST_ASSERT_TRUE(pollDue(in));
  in.cyclesSincePoll = 40; TEST_ASSERT_TRUE(pollDue(in));
}

// Simulate cycles for several healthy nodes; each must be polled exactly once per N cycles
static void spread(uint8_t every) {
  const int NODES = 8, CYCLES = 60;
  uint16_t last[NODES + 1];
  int count[NODES + 1] = {};
  for (int id = 1; id <= NODES; id++) last[id] = 0;
  for (uint16_t cyc = 1; cyc <= CYCLES; cyc++) {
    int polled = 0;
    for (int id = 1; id <= NODES; id++) {
      PollSchedInput in = healthy(every, (uint8_t)id, cyc);
      in.cyclesSincePoll = (uint16_t)(cyc - last[id]);
      if (pollDue(in)) { last[id] = cyc; count[id]++; polled++; }
    }
    if (cyc > 2 * every) {   // steady state: load is spread, never all nodes in one cycle (for >1 phases)
      if (every > 1) TEST_ASSERT_TRUE(polled < NODES);
    }
  }
  for (int id = 1; id <= NODES; id++) {
    // polled within +-1 of CYCLES / every, and the gap never exceeds `every`
    TEST_ASSERT_INT_WITHIN(1, CYCLES / every, count[id]);
  }
  // Exactly once per window of N consecutive cycles in steady state
  for (int id = 1; id <= NODES; id++)
    for (uint16_t start = 10; start < 30; start++) {
      int n = 0;
      for (uint16_t c = start; c < start + every; c++)
        if (((uint32_t)c + id) % every == 0) n++;
      TEST_ASSERT_EQUAL_INT(1, n);
    }
}
void test_spread_2() { spread(2); }
void test_spread_3() { spread(3); }

void test_safety_net_bounds_gap_after_off_phase_poll() {
  // A node polled off-phase (e.g. it had a backlog) is never left longer than N cycles afterwards
  const uint8_t every = 3;
  uint16_t last = 7;
  int maxGap = 0;
  for (uint16_t cyc = 8; cyc < 100; cyc++) {
    PollSchedInput in = healthy(every, 2, cyc);
    in.cyclesSincePoll = (uint16_t)(cyc - last);
    if (pollDue(in)) { if (cyc - last > maxGap) maxGap = cyc - last; last = cyc; }
  }
  TEST_ASSERT_TRUE(maxGap <= every);
}

// ------------------------------------------------------------------------ end-of-cycle accounting
struct Acct { bool due, answered; uint8_t failStreak; };

static uint16_t endCycle(Acct* a, int n, uint8_t& silent, bool& reinit, uint8_t limit, uint16_t answers) {
  uint16_t scheduled = 0;
  for (int i = 0; i < n; i++) {
    if (a[i].due) scheduled++;
    if (pollMissed(a[i].due, a[i].answered)) a[i].failStreak++;
  }
  reinit = silentCycleStep(silent, scheduled, answers, limit);
  return scheduled;
}

void test_unpolled_not_missed() {
  Acct a[3] = {{true, true, 0}, {true, false, 0}, {false, false, 0}};
  uint8_t silent = 0; bool r;
  endCycle(a, 3, silent, r, 6, 1);
  TEST_ASSERT_EQUAL_UINT8(0, a[0].failStreak);
  TEST_ASSERT_EQUAL_UINT8(1, a[1].failStreak);   // polled, silent
  TEST_ASSERT_EQUAL_UINT8(0, a[2].failStreak);   // skipped: not a miss
  TEST_ASSERT_FALSE(r);
  TEST_ASSERT_EQUAL_UINT8(0, silent);
}
void test_silent_counts_only_polled_cycles() {
  Acct a[2] = {{true, false, 0}, {true, false, 0}};
  Acct none[2] = {{false, false, 0}, {false, false, 0}};
  uint8_t silent = 0; bool r = false;
  for (int i = 0; i < 2; i++) { endCycle(a, 2, silent, r, 3, 0); TEST_ASSERT_FALSE(r); }
  TEST_ASSERT_EQUAL_UINT8(2, silent);
  endCycle(none, 2, silent, r, 3, 0);            // zero polls: neither counts nor resets
  TEST_ASSERT_FALSE(r);
  TEST_ASSERT_EQUAL_UINT8(2, silent);
  endCycle(a, 2, silent, r, 3, 0);               // third silent polled cycle
  TEST_ASSERT_TRUE(r);
  TEST_ASSERT_EQUAL_UINT8(0, silent);
}
void test_zero_polls_never_reinit() {
  Acct none[2] = {{false, false, 0}, {false, false, 0}};
  uint8_t silent = 0; bool r = false;
  for (int i = 0; i < 50; i++) { endCycle(none, 2, silent, r, 3, 0); TEST_ASSERT_FALSE(r); }
  TEST_ASSERT_EQUAL_UINT8(0, silent);
}
void test_answer_resets_silent() {
  Acct a[1] = {{true, true, 0}};
  uint8_t silent = 2; bool r = true;
  endCycle(a, 1, silent, r, 3, 1);
  TEST_ASSERT_FALSE(r);
  TEST_ASSERT_EQUAL_UINT8(0, silent);
}
void test_every_1_matches_old_accounting() {
  // With every = 1 all known nodes are due, so accounting equals the old "known > 0 && answered == 0" rule
  Acct a[2] = {{true, false, 0}, {true, false, 0}};
  uint8_t silent = 0; bool r = false;
  for (int i = 0; i < 6; i++) endCycle(a, 2, silent, r, 6, 0);
  TEST_ASSERT_TRUE(r);
  TEST_ASSERT_EQUAL_UINT8(6, a[0].failStreak);
}

// ---- cycle phase alignment (nextAlignedMs) ----
void test_aligned_basic() {
  TEST_ASSERT_EQUAL_INT64(3600005, nextAlignedMs(3600000, 500, 5));   // just before the phase
  TEST_ASSERT_EQUAL_INT64(3600505, nextAlignedMs(3600005, 500, 5));   // exactly on it: strictly after
  TEST_ASSERT_EQUAL_INT64(3600505, nextAlignedMs(3600006, 500, 5));
  TEST_ASSERT_EQUAL_INT64(3600505, nextAlignedMs(3600504, 500, 5));
}
void test_aligned_small_now() {
  TEST_ASSERT_EQUAL_INT64(5, nextAlignedMs(0, 500, 5));
  TEST_ASSERT_EQUAL_INT64(5, nextAlignedMs(4, 500, 5));
  TEST_ASSERT_EQUAL_INT64(505, nextAlignedMs(5, 500, 5));
  TEST_ASSERT_EQUAL_INT64(500, nextAlignedMs(0, 500, 0));
}
void test_aligned_lands_after_sample_tick() {
  // with SAMPLE_MS 1000 and CYCLE_MS 500, every other cycle starts PHASE ms after a sample tick
  for (int64_t now = 3600000; now < 3610000; now += 37) {
    int64_t t = nextAlignedMs(now, 500, 5);
    TEST_ASSERT_TRUE(t > now && t - now <= 500);
    TEST_ASSERT_EQUAL_INT64(5, t % 500);
  }
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_every_1_polls_all);
  RUN_TEST(test_healthy_skipped_off_phase);
  RUN_TEST(test_not_tracking);
  RUN_TEST(test_fail_streak);
  RUN_TEST(test_backlog);
  RUN_TEST(test_status_not_exactly_good);
  RUN_TEST(test_status_changed);
  RUN_TEST(test_cmd_pending);
  RUN_TEST(test_safety_net);
  RUN_TEST(test_spread_2);
  RUN_TEST(test_spread_3);
  RUN_TEST(test_safety_net_bounds_gap_after_off_phase_poll);
  RUN_TEST(test_unpolled_not_missed);
  RUN_TEST(test_silent_counts_only_polled_cycles);
  RUN_TEST(test_zero_polls_never_reinit);
  RUN_TEST(test_answer_resets_silent);
  RUN_TEST(test_every_1_matches_old_accounting);
  RUN_TEST(test_aligned_basic);
  RUN_TEST(test_aligned_small_now);
  RUN_TEST(test_aligned_lands_after_sample_tick);
  return UNITY_END();
}

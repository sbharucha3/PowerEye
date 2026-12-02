#include <unity.h>
#include <vector>
#include <map>
#include "nodesel.h"
#include "seqtrack.h"

void setUp() {}
void tearDown() {}

// ----------------------------------------------------------------------------------------- SeqTrack
void test_seq_in_order() {
  SeqTrack s; s.contig = 10;
  TEST_ASSERT_TRUE(s.accept(11)); TEST_ASSERT_EQUAL_UINT16(11, s.contig); TEST_ASSERT_EQUAL_UINT64(0, s.mask);
  TEST_ASSERT_TRUE(s.accept(12)); TEST_ASSERT_EQUAL_UINT16(12, s.contig);
}
void test_seq_gap_and_fill() {
  SeqTrack s; s.contig = 10;
  TEST_ASSERT_TRUE(s.accept(13));                       // gap 11,12
  TEST_ASSERT_EQUAL_UINT16(10, s.contig);
  TEST_ASSERT_EQUAL_UINT64(1ULL << 2, s.mask);
  TEST_ASSERT_EQUAL_UINT16(2, s.backlog(13));
  TEST_ASSERT_TRUE(s.accept(12));
  TEST_ASSERT_EQUAL_UINT16(1, s.backlog(13));
  TEST_ASSERT_TRUE(s.accept(11));
  TEST_ASSERT_EQUAL_UINT16(13, s.contig); TEST_ASSERT_EQUAL_UINT64(0, s.mask);
  TEST_ASSERT_EQUAL_UINT16(0, s.backlog(13));
  TEST_ASSERT_EQUAL_UINT32(0, s.lost);
}
void test_seq_duplicates_and_old() {
  SeqTrack s; s.contig = 10;
  s.accept(11); s.accept(14);
  TEST_ASSERT_FALSE(s.accept(11));                      // at/below contig
  TEST_ASSERT_FALSE(s.accept(5));
  TEST_ASSERT_FALSE(s.accept(14));                      // duplicate above contig
  TEST_ASSERT_FALSE(s.accept(11));
  TEST_ASSERT_EQUAL_UINT16(11, s.contig);
}
void test_seq_wraparound() {
  SeqTrack s; s.contig = 65530;
  for (uint16_t q = 65531; q != 6; q++) TEST_ASSERT_TRUE(s.accept(q));   // 65531..65535,0..5
  TEST_ASSERT_EQUAL_UINT16(5, s.contig);
  TEST_ASSERT_FALSE(s.accept(65535));                   // old, across the wrap
  SeqTrack t; t.contig = 65534;
  TEST_ASSERT_TRUE(t.accept(2));                        // gap over the wrap
  TEST_ASSERT_EQUAL_UINT16(3, t.backlog(2));
  TEST_ASSERT_TRUE(t.accept(0)); TEST_ASSERT_TRUE(t.accept(65535)); TEST_ASSERT_TRUE(t.accept(1));
  TEST_ASSERT_EQUAL_UINT16(2, t.contig);
}
void test_seq_giveup_counts_lost() {
  SeqTrack s; s.contig = 100;
  TEST_ASSERT_TRUE(s.accept(100 + BACKFILL_WINDOW));    // d = 63: still inside the window
  TEST_ASSERT_EQUAL_UINT16(100, s.contig); TEST_ASSERT_EQUAL_UINT32(0, s.lost);
  TEST_ASSERT_TRUE(s.accept(100 + BACKFILL_WINDOW + 1)); // one beyond: give up on the oldest gap (101)
  TEST_ASSERT_EQUAL_UINT16(101, s.contig); TEST_ASSERT_EQUAL_UINT32(1, s.lost);
  SeqTrack t; t.contig = 0;
  TEST_ASSERT_TRUE(t.accept(1000));                     // far ahead: everything in between is lost
  TEST_ASSERT_EQUAL_UINT32(1000 - 1 - (BACKFILL_WINDOW - 1), t.lost);
  TEST_ASSERT_EQUAL_UINT16(1000 - BACKFILL_WINDOW, t.contig);
  TEST_ASSERT_EQUAL_UINT16(BACKFILL_WINDOW - 1, t.backlog(1000));
}
void test_seq_giveup_keeps_received() {
  SeqTrack s; s.contig = 0;
  s.accept(2);                                          // received, 1 missing
  TEST_ASSERT_TRUE(s.accept(BACKFILL_WINDOW + 1));      // d=64: shifts once, giving up on seq 1
  TEST_ASSERT_EQUAL_UINT16(2, s.contig);                // 2 was received, so contig moves on to it
  TEST_ASSERT_EQUAL_UINT32(1, s.lost);
}
void test_seq_far_old_rejected() {
  SeqTrack s; s.contig = 100;
  TEST_ASSERT_FALSE(s.accept(100 + 32768));             // "older" half of the circle
}

// ----------------------------------------------------------------------------------------- hold runs
static Stored mk(uint16_t seq, uint16_t v = 23000, int16_t a = 500, int16_t t = 3000, uint8_t st = 1, int32_t dt = 0) {
  Stored s{}; s.seq = seq; s.tLocalMs = 100000 + (uint32_t)seq * SAMPLE_MS + dt;
  s.d.voltage_cV = v; s.d.current_cA = a; s.d.temp_cC = t; s.d.status = st; s.d.power_dW = 0;
  s.d.frequency_cHz = 6000; s.d.voltageThd_cPct = 300; s.d.currentThd_cPct = 1500;
  return s;
}
static const HoldBands B0 = {0, 0, 0, 0, 0};
static const HoldBands B1 = {50, 5, 1, 2, 20};

struct Vec {
  std::vector<Stored> v; uint16_t first = 1;
  const Stored* operator()(uint16_t seq) const {
    uint16_t o = seq - first; return o < v.size() ? &v[o] : nullptr;
  }
};
static Vec series(uint16_t first, int n) {
  Vec x; x.first = first;
  for (int i = 0; i < n; i++) { Stored s = mk(first + i); s.tLocalMs = 100000 + (uint32_t)i * SAMPLE_MS; x.v.push_back(s); }
  return x;
}
static uint8_t run(const Vec& x, uint16_t base, const HoldBands& b, unsigned maxLen = 255) {
  return holdRunLength(*x(base), base, base + 1, maxLen, b, x);
}

void test_hold_frequency_thd() {
  Vec x = series(1, 4);
  TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[1].d.frequency_cHz = 6002; TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));          // 0.02 Hz: inside
  x.v[1].d.frequency_cHz = 6003; TEST_ASSERT_EQUAL_UINT8(0, run(x, 1, B1));          // 0.03 Hz: breaks
  x.v[1].d.frequency_cHz = 6000; x.v[2].d.voltageThd_cPct = 321; TEST_ASSERT_EQUAL_UINT8(1, run(x, 1, B1));
  x.v[2].d.voltageThd_cPct = 300; x.v[3].d.currentThd_cPct = 1480; TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[3].d.currentThd_cPct = SENSOR_NA; TEST_ASSERT_EQUAL_UINT8(2, run(x, 1, B1));  // n/a vs value: breaks
  for (auto& st : x.v) st.d.currentThd_cPct = SENSOR_NA;
  TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));                                          // n/a matches n/a
}
void test_hold_exact_repeats() {
  Vec x = series(1, 11);
  TEST_ASSERT_EQUAL_UINT8(10, run(x, 1, B0));
  x.v[4].d.voltage_cV += 1;                              // seq 5 differs by 1 cV
  TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B0));             // seqs 2,3,4
  TEST_ASSERT_EQUAL_UINT8(10, run(x, 1, B1));            // inside the deadband
}
void test_hold_deadband_edges() {
  Vec x = series(1, 4);
  x.v[1].d.voltage_cV = 23000 + 50;                      // exactly the band: passes
  TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[1].d.voltage_cV = 23000 - 50; TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[1].d.voltage_cV = 23000 + 51; TEST_ASSERT_EQUAL_UINT8(0, run(x, 1, B1));   // just over: breaks at seq 2
  x.v[1].d.voltage_cV = 23000; x.v[2].d.current_cA = 500 + 5;         TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[2].d.current_cA = 500 - 5;                         TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));
  x.v[2].d.current_cA = 500 + 6;                         TEST_ASSERT_EQUAL_UINT8(1, run(x, 1, B1));
}
void test_hold_not_chained() {
  // each step is within the band of the previous sample, but drifts away from the reference
  Vec x = series(1, 8);
  for (int i = 0; i < 8; i++) x.v[i].d.voltage_cV = 23000 + 20 * i;     // seq 1..8: 0,20,40,60,...
  TEST_ASSERT_EQUAL_UINT8(2, run(x, 1, B1));             // 20, 40 pass; 60 > 50 breaks
}
void test_hold_status_breaks() {
  Vec x = series(1, 6);
  x.v[3].d.status = 2;                                   // seq 4 (e.g. alarm)
  TEST_ASSERT_EQUAL_UINT8(2, run(x, 1, B1));
  x.v[3].d.status = 1; x.v[1].d.status = 3;
  TEST_ASSERT_EQUAL_UINT8(0, run(x, 1, B1));             // even a one-bit change right away: no hold
}
void test_hold_temperature() {
  Vec x = series(1, 5);                                  // 30.00 C
  x.v[1].d.temp_cC = 3049;                               // rounds to 30: same whole degree
  x.v[2].d.temp_cC = 3149;                               // rounds to 31: diff 1 -> ok (band 1)
  TEST_ASSERT_EQUAL_UINT8(4, run(x, 1, B1));
  x.v[3].d.temp_cC = 3250;                               // rounds to 33 (lroundf half away): diff 3 -> break
  TEST_ASSERT_EQUAL_UINT8(2, run(x, 1, B1));
  TEST_ASSERT_EQUAL_UINT8(1, run(x, 1, B0));             // 0 band: seq 2 same whole degree, seq 3 differs
  TEST_ASSERT_EQUAL_INT(30, wholeDegrees(3049)); TEST_ASSERT_EQUAL_INT(31, wholeDegrees(3050));
  TEST_ASSERT_EQUAL_INT(-31, wholeDegrees(-3050)); TEST_ASSERT_EQUAL_INT(127, wholeDegrees(30000));
}
void test_hold_spacing_realign() {
  Vec x = series(1, 8);
  for (int i = 4; i < 8; i++) x.v[i].tLocalMs += 400;    // realign after seq 4: later samples shifted
  TEST_ASSERT_EQUAL_UINT8(3, run(x, 1, B1));             // seqs 2,3,4 ok; seq 5 is 400 ms off
  Vec y = series(1, 8);
  y.v[2].tLocalMs += SAMPLE_MS / 4; y.v[3].tLocalMs -= SAMPLE_MS / 4;   // exactly the tolerance: ok
  TEST_ASSERT_EQUAL_UINT8(7, run(y, 1, B1));
  y.v[4].tLocalMs += SAMPLE_MS / 4 + 1;
  TEST_ASSERT_EQUAL_UINT8(3, run(y, 1, B1));
  Vec z = series(1, 4); z.v[2].tLocalMs += SAMPLE_MS;    // a skipped/duplicated slot
  TEST_ASSERT_EQUAL_UINT8(1, run(z, 1, B1));
}
void test_hold_cap_and_ring_end() {
  Vec x = series(1, 400);
  TEST_ASSERT_EQUAL_UINT8(255, run(x, 1, B1));           // 399 would match, byte caps it
  TEST_ASSERT_EQUAL_UINT8(100, run(x, 1, B1, 100));
  TEST_ASSERT_EQUAL_UINT8(255, run(x, 100, B1));
  TEST_ASSERT_EQUAL_UINT8(5, run(x, 395, B1));           // ring ends at 400
  TEST_ASSERT_EQUAL_UINT8(0, run(x, 400, B1));
}
void test_hold_wrap_seq() {
  Vec x = series(65530, 12);                             // 65530..65535,0..5
  TEST_ASSERT_EQUAL_UINT8(11, run(x, 65530, B1));
}
void test_hold_anchor_base() {
  HoldAnchor a; uint16_t base = 0;
  TEST_ASSERT_FALSE(holdBase(a, false, 50, base));
  TEST_ASSERT_TRUE(holdBase(a, true, 50, base)); TEST_ASSERT_EQUAL_UINT16(50, base);
  a.set(50, 60);
  TEST_ASSERT_TRUE(holdBase(a, true, 60, base)); TEST_ASSERT_EQUAL_UINT16(50, base);   // inside: keep the base
  TEST_ASSERT_TRUE(holdBase(a, true, 50, base)); TEST_ASSERT_EQUAL_UINT16(50, base);   // the base itself
  TEST_ASSERT_TRUE(holdBase(a, true, 61, base)); TEST_ASSERT_EQUAL_UINT16(61, base);   // beyond: new base
  TEST_ASSERT_FALSE(a.valid);                                                          // ...and the anchor is dropped
  a.set(50, 60);
  TEST_ASSERT_FALSE(holdBase(a, false, 60, base)); TEST_ASSERT_FALSE(a.valid);          // forgotten
}

// ----------------------------------------------------------------------------------------- end-to-end
// Pure simulation of one node and the hub's bookkeeping, through the real codec.
struct Sim {
  // node
  std::vector<Stored> ring;                // seq = index + 1
  HoldAnchor anchor;
  uint32_t (*value)(uint16_t seq) = nullptr;
  // hub
  SeqTrack sq; HubHold hh; bool tracking = false; uint16_t newest = 0; uint16_t bootBuffered = 0;
  std::map<uint16_t, Stored> got;          // what the hub holds for each seq
  std::map<uint16_t, int64_t> gotT;
  bool allowHold = true;
  int replies = 0, holdReplies = 0, sampleBytes = 0;
  size_t bytesSent = 0;
  uint32_t samplesHeld = 0;

  // node samples (called once per second of simulated time)
  uint8_t statusAt(uint16_t) { return 1; }
  void sample(uint16_t v, int16_t a, int16_t t, uint8_t st, int32_t jitterMs = 0) {
    Stored s{}; s.seq = (uint16_t)(ring.size() + 1); s.tLocalMs = 1000u * s.seq + jitterMs;
    s.d.voltage_cV = v; s.d.current_cA = a; s.d.temp_cC = t; s.d.status = st; s.d.power_dW = 0;
    ring.push_back(s);
  }
  const Stored* get(uint16_t seq) const {
    uint16_t o = seq - 1; return o < ring.size() ? &ring[o] : nullptr;
  }
  uint16_t nodeNewest() const { return (uint16_t)ring.size(); }

  // one poll/reply exchange. lostReply: the node answers but the hub never hears it.
  // Returns the decoded reply length.
  size_t exchange(bool lostReply = false, ReplyMsg* outMsg = nullptr, bool timely = true) {
    PollMsg p; p.id = 1;
    if (!tracking) p.flags |= POLL_FLAG_FRESH;
    else { p.haveSeq = sq.contig; p.haveMask = sq.mask; }
    if (allowHold && hh.armPoll(sq, tracking)) p.flags |= POLL_FLAG_HOLD_OK;
    uint8_t pb[POLL_MAX_BYTES]; PollMsg pq;
    TEST_ASSERT_TRUE(decodePoll(pb, encodePoll(p, pb), pq));
    // node
    bool fresh = pq.flags & POLL_FLAG_FRESH;
    uint16_t oldest = 1;
    ReplyPlan plan = planReply(fresh, pq.flags & POLL_FLAG_HOLD_OK, pq.haveSeq, pq.haveMask, oldest, nodeNewest(),
                               ring.size(), anchor, holdBandsDefault(), [&](uint16_t s) { return get(s); });
    ReplyMsg r; r.id = 1; r.bootId = 7; r.newestSeq = nodeNewest(); r.buffered = (uint16_t)ring.size();
    r.holdLen = plan.holdLen;
    for (int i = 0; i < plan.n; i++) {
      const Stored* st = get(plan.seq[i]);
      r.smp[i].seq = st->seq; r.smp[i].ageMs = 5000u * 0 + (nodeNow() - st->tLocalMs); r.smp[i].d = st->d;
    }
    r.count = plan.n;
    uint8_t rb[REPLY_MAX_BYTES];
    size_t len = encodeReply(r, rb);
    TEST_ASSERT_TRUE(len <= REPLY_MAX_BYTES);
    bytesSent += len;
    if (lostReply) return len;
    replies++;
    ReplyMsg h;
    TEST_ASSERT_TRUE(decodeReply(rb, len, h));
    if (outMsg) *outMsg = h;
    hubReceive(h, timely);
    return len;
  }
  uint32_t nodeNow() const { return 1000u * (ring.size() + 1) + 200; }   // reply goes out 200 ms after the newest sample

  void hubReceive(const ReplyMsg& h, bool timely) {
    int64_t replyStart = nodeNow();
    if (!tracking) {
      uint16_t back = h.buffered < BACKFILL_WINDOW ? h.buffered : BACKFILL_WINDOW;
      if (back == 0) back = 1;
      tracking = true; sq.contig = h.newestSeq - back; sq.mask = 0; hh.reset();
    }
    newest = h.newestSeq;
    if (h.holdLen) {
      uint16_t first; int64_t t0; SensorData d;
      uint8_t k = hh.acceptHold(sq, h.newestSeq, h.holdLen, timely, first, t0, d);
      for (uint16_t i = 1; i <= k; i++) {
        Stored s; s.seq = first + i - 1; s.d = d; s.tLocalMs = 0; got[s.seq] = s; gotT[s.seq] = holdTime(t0, i);
      }
      samplesHeld += k;
    }
    for (int i = 0; i < h.count; i++) {
      const ReplySample& w = h.smp[i];
      int64_t t = snapGrid(replyStart - (int64_t)w.ageMs);
      if (!hh.acceptSample(sq, w.seq, t, w.d)) continue;
      Stored s; s.seq = w.seq; s.d = w.d; got[w.seq] = s; gotT[w.seq] = t;
    }
  }

  // Check every seq the hub holds against what the node really sampled (within the deadbands)
  void checkAgainstNode(const HoldBands& b = B1) {
    for (auto& kv : got) {
      const Stored* n = get(kv.first);
      TEST_ASSERT_NOT_NULL(n);
      const SensorData& h = kv.second.d;
      TEST_ASSERT_TRUE(abs((int)h.voltage_cV - (int)n->d.voltage_cV) <= b.dv);
      TEST_ASSERT_TRUE(abs((int)h.current_cA - (int)n->d.current_cA) <= b.di);
      TEST_ASSERT_TRUE(abs(wholeDegrees(h.temp_cC) - wholeDegrees(n->d.temp_cC)) <= b.dt);
      TEST_ASSERT_EQUAL_UINT8(n->d.status, h.status);
      int64_t tn = n->tLocalMs;
      TEST_ASSERT_TRUE(llabs(gotT[kv.first] - tn) <= SAMPLE_MS / 4 + 20);
    }
  }
};

static void constant(Sim& s, int n) { for (int i = 0; i < n; i++) s.sample(23000, 500, 3000, 1); }

// Bring the hub up to date on a constant series (one sample per exchange), then return.
static void warmup(Sim& s, int n) { for (int i = 0; i < n; i++) { constant(s, 1); s.exchange(); } }

static int repliesToCatchUp(bool allowHold, int backlog, size_t* bytes = nullptr) {
  Sim s; s.allowHold = allowHold;
  warmup(s, 20);
  TEST_ASSERT_EQUAL_UINT16(s.nodeNewest(), s.sq.contig);
  constant(s, backlog);                                  // outage: samples taken, no polls
  int before = s.replies; size_t b0 = s.bytesSent;
  int guard = 0;
  while (s.sq.contig != s.nodeNewest() || s.sq.mask) { constant(s, 0); s.exchange(); TEST_ASSERT_TRUE(++guard < 100); }
  s.checkAgainstNode();
  // every sample of the outage is in the hub's history with a time on the grid
  for (uint16_t q = 21; q <= s.nodeNewest(); q++) {
    TEST_ASSERT_TRUE(s.got.count(q));
    TEST_ASSERT_EQUAL_INT64(0, s.gotT[q] % SAMPLE_MS);
  }
  if (bytes) *bytes = s.bytesSent - b0;
  return s.replies - before;
}

void test_e2e_backlog64_one_reply() {
  size_t bOld, bNew;
  int before = repliesToCatchUp(false, 64, &bOld);
  int after  = repliesToCatchUp(true, 64, &bNew);
  printf("[e2e] 64-sample constant backlog: %d replies / %u B without hold, %d replies / %u B with hold\n",
         before, (unsigned)bOld, after, (unsigned)bNew);
  TEST_ASSERT_TRUE(before >= 21);
  TEST_ASSERT_EQUAL_INT(1, after);
}

void test_e2e_backlog_with_new_sample_each_poll() {
  // realistic: the node keeps sampling while the hub catches up
  Sim s; warmup(s, 20); constant(s, 64);
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 50) { constant(s, 1); s.exchange(); n++; }
  TEST_ASSERT_TRUE(n <= 2);
  s.checkAgainstNode();
}

void test_e2e_steady_state_hold_only() {
  Sim s; warmup(s, 5);
  ReplyMsg m; size_t len = 0;
  uint32_t h0 = s.samplesHeld;
  for (int i = 0; i < 10; i++) { constant(s, 1); len = s.exchange(false, &m); }
  TEST_ASSERT_EQUAL(REPLY_HDR_BYTES + HOLD_BYTES, len);   // hold-only reply, no samples
  TEST_ASSERT_EQUAL_UINT8(1, m.holdLen);
  TEST_ASSERT_EQUAL_UINT8(0, m.count);
  TEST_ASSERT_EQUAL_UINT16(s.nodeNewest(), s.sq.contig);
  TEST_ASSERT_EQUAL_UINT32(10, s.samplesHeld - h0);
}

void test_e2e_mixed_run() {
  Sim s; warmup(s, 10);
  constant(s, 10);                                       // 11..20 constant
  s.sample(23000, 500, 3000, 3);                         // alarm status: never held
  constant(s, 5);
  s.sample(23200, 500, 3000, 1);                         // step change: breaks the run
  for (int i = 0; i < 8; i++) s.sample(23210, 500, 3000, 1);
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 50) { s.exchange(); n++; }
  TEST_ASSERT_TRUE(n <= 8);
  s.checkAgainstNode();
  TEST_ASSERT_EQUAL_UINT8(3, s.got[21].d.status);        // the alarm sample arrived as itself
  TEST_ASSERT_EQUAL_UINT16(23200, s.got[27].d.voltage_cV);
  for (uint16_t q = 11; q <= s.nodeNewest(); q++) TEST_ASSERT_TRUE(s.got.count(q));
}

void test_e2e_error_bounded_on_ramp() {
  // A slow ramp (7 cV per sample) crosses the deadband every ~7 samples. With references chained the error
  // would creep up; it must stay within the band for the whole run, with lost replies and outages mixed in.
  Sim s; uint32_t rng = 12345;
  auto rnd = [&]() { rng = rng * 1664525u + 1013904223u; return (rng >> 16) & 0xFF; };
  for (int i = 0; i < 1500; i++) {
    s.sample((uint16_t)(20000 + 7 * i), 500, 3000, 1, (int32_t)(rnd() % 40) - 20);
    if (rnd() < 51) continue;                            // ~20 % polls get no exchange at all (outage bursts)
    s.exchange(rnd() < 51);                              // ~20 % replies lost
    if (i % 4 == 0 && s.tracking) s.checkAgainstNode();
  }
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 200) { s.exchange(); n++; }
  s.checkAgainstNode();
  TEST_ASSERT_TRUE(s.samplesHeld > 0);
}

void test_e2e_stale_hold_rejected_then_recovers() {
  Sim s; warmup(s, 10);
  constant(s, 20);
  // Poll 1 arms the hub (contig=10); its hold reply is held back. Poll 2's reply (same reference) arrives first
  // and moves contig. The delayed reply 1 must not be applied (its reference is stale).
  PollMsg p; p.id = 1; p.haveSeq = s.sq.contig;
  TEST_ASSERT_TRUE(s.hh.armPoll(s.sq, true));
  uint16_t refAtPoll = s.sq.contig;
  ReplyMsg r1; r1.id = 1; r1.bootId = 7; r1.newestSeq = s.nodeNewest(); r1.buffered = 30; r1.holdLen = 20; r1.count = 0;
  // an ordinary reply that advances contig (3 normal samples after the hub's contig)
  ReplyMsg r2 = r1; r2.holdLen = 0; r2.count = 3;
  for (int i = 0; i < 3; i++) {
    const Stored* st = s.get(refAtPoll + 1 + i);
    r2.smp[i].seq = st->seq; r2.smp[i].ageMs = s.nodeNow() - st->tLocalMs; r2.smp[i].d = st->d;
  }
  s.hubReceive(r2, true);
  TEST_ASSERT_EQUAL_UINT16(refAtPoll + 3, s.sq.contig);
  uint16_t before = s.sq.contig;
  s.hubReceive(r1, true);                                // stale hold
  TEST_ASSERT_EQUAL_UINT16(before, s.sq.contig);
  TEST_ASSERT_EQUAL_UINT32(1, s.hh.rejected);
  // and a late-but-not-stale-looking one is rejected when not timely
  TEST_ASSERT_TRUE(s.hh.armPoll(s.sq, true));
  s.hubReceive(r1, false);
  TEST_ASSERT_EQUAL_UINT32(2, s.hh.rejected);
  // no livelock: normal exchanges finish the job
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 20) { s.exchange(); n++; }
  TEST_ASSERT_TRUE(n <= 2);
  s.checkAgainstNode();
}

void test_e2e_rejected_hold_still_recovers() {
  // The node answers with a hold + the newest sample, but the hub rejects the hold part (stale): the node
  // is then asked again with a gap, and must send ordinary samples (no HOLD_OK while there is a gap).
  Sim s; warmup(s, 10); constant(s, 30);
  ReplyMsg m;
  s.exchange(false, &m, /*timely=*/false);               // hub treats the hold as untimely
  TEST_ASSERT_TRUE(m.holdLen > 0);
  TEST_ASSERT_EQUAL_UINT32(1, s.hh.rejected);
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 30) { s.exchange(); n++; }
  TEST_ASSERT_TRUE(n < 30);
  for (uint16_t q = 11; q <= s.nodeNewest(); q++) TEST_ASSERT_TRUE(s.got.count(q));
  s.checkAgainstNode();
}

void test_e2e_hub_restart_and_fresh() {
  Sim s; warmup(s, 30);
  s.tracking = false; s.hh.reset(); s.sq = SeqTrack(); s.got.clear(); s.gotT.clear();   // hub reboot
  constant(s, 1);
  ReplyMsg m; s.exchange(false, &m);
  TEST_ASSERT_EQUAL_UINT8(0, m.holdLen);                 // fresh poll: never a hold
  int n = 0;
  while ((s.sq.contig != s.nodeNewest() || s.sq.mask) && n < 30) { constant(s, 1); s.exchange(); n++; }
  s.checkAgainstNode();
}

void test_e2e_hold_disabled_by_hub() {
  Sim s; s.allowHold = false; warmup(s, 10);
  ReplyMsg m; constant(s, 1); s.exchange(false, &m);
  TEST_ASSERT_EQUAL_UINT8(0, m.holdLen);
  TEST_ASSERT_EQUAL_UINT32(0, s.samplesHeld);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_seq_in_order);
  RUN_TEST(test_seq_gap_and_fill);
  RUN_TEST(test_seq_duplicates_and_old);
  RUN_TEST(test_seq_wraparound);
  RUN_TEST(test_seq_giveup_counts_lost);
  RUN_TEST(test_seq_giveup_keeps_received);
  RUN_TEST(test_seq_far_old_rejected);
  RUN_TEST(test_hold_exact_repeats);
  RUN_TEST(test_hold_deadband_edges);
  RUN_TEST(test_hold_not_chained);
  RUN_TEST(test_hold_status_breaks);
  RUN_TEST(test_hold_temperature);
  RUN_TEST(test_hold_spacing_realign);
  RUN_TEST(test_hold_cap_and_ring_end);
  RUN_TEST(test_hold_wrap_seq);
  RUN_TEST(test_hold_anchor_base);
  RUN_TEST(test_e2e_backlog64_one_reply);
  RUN_TEST(test_e2e_backlog_with_new_sample_each_poll);
  RUN_TEST(test_e2e_steady_state_hold_only);
  RUN_TEST(test_e2e_mixed_run);
  RUN_TEST(test_e2e_error_bounded_on_ramp);
  RUN_TEST(test_e2e_stale_hold_rejected_then_recovers);
  RUN_TEST(test_e2e_rejected_hold_still_recovers);
  RUN_TEST(test_e2e_hub_restart_and_fresh);
  RUN_TEST(test_e2e_hold_disabled_by_hub);
  RUN_TEST(test_hold_frequency_thd);
  return UNITY_END();
}

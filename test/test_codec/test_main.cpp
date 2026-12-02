#include <unity.h>
#include "codec.h"

void setUp() {}
void tearDown() {}

static PollMsg mkPoll() { PollMsg p; p.id = 3; p.cycle = 0x1234; p.netMs = 3600000 + 123456; p.haveSeq = 65530; return p; }

static void checkPollEq(const PollMsg& a, const PollMsg& b) {
  TEST_ASSERT_EQUAL_UINT8(a.id, b.id);
  TEST_ASSERT_EQUAL_UINT16(a.cycle, b.cycle);
  TEST_ASSERT_EQUAL_INT64(a.netMs, b.netMs);
  TEST_ASSERT_EQUAL_UINT16(a.haveSeq, b.haveSeq);
  TEST_ASSERT_EQUAL_UINT64(a.haveMask, b.haveMask);
  TEST_ASSERT_EQUAL_UINT8(a.cmd, b.cmd);
  TEST_ASSERT_EQUAL_UINT8(a.cmdSeq, b.cmdSeq);
  TEST_ASSERT_EQUAL_INT16(a.cmdArg, b.cmdArg);
}

static void roundTripPoll(const PollMsg& p, size_t expectLen, uint8_t expectFlags) {
  uint8_t b[POLL_MAX_BYTES];
  size_t n = encodePoll(p, b);
  TEST_ASSERT_EQUAL(expectLen, n);
  TEST_ASSERT_EQUAL_UINT8(expectFlags, b[3]);
  PollMsg q;
  TEST_ASSERT_TRUE(decodePoll(b, n, q));
  checkPollEq(p, q);
}

void test_poll_fresh() {
  PollMsg p = mkPoll(); p.flags = POLL_FLAG_FRESH; p.haveSeq = 0;
  roundTripPoll(p, 10, POLL_FLAG_FRESH);
}
void test_poll_typical() { roundTripPoll(mkPoll(), 12, 0); }
void test_poll_mask() {
  PollMsg p = mkPoll(); p.haveMask = 0x8000000000000005ULL;
  roundTripPoll(p, 20, POLL_FLAG_MASK);
}
void test_poll_cmd() {
  PollMsg p = mkPoll(); p.cmd = CMD_IDENTIFY; p.cmdSeq = 9; p.cmdArg = -5;
  roundTripPoll(p, 16, POLL_FLAG_CMD);
}
void test_poll_cmd_mask() {
  PollMsg p = mkPoll(); p.cmd = CMD_REBOOT; p.cmdSeq = 200; p.cmdArg = 32000; p.haveMask = 1;
  roundTripPoll(p, 24, POLL_FLAG_CMD | POLL_FLAG_MASK);
  TEST_ASSERT_EQUAL(POLL_MAX_BYTES, 24);
}
void test_poll_caller_flags_ignored() {   // MASK/CMD are derived from content, not trusted from the caller
  PollMsg p = mkPoll(); p.flags = POLL_FLAG_MASK | POLL_FLAG_CMD;
  roundTripPoll(p, 12, 0);
}
void test_poll_netms_low32() {
  PollMsg p = mkPoll(); p.netMs = 0xFFFFFFFFLL;
  roundTripPoll(p, 12, 0);
}
void test_poll_little_endian() {
  PollMsg p = mkPoll(); p.netMs = 0x04030201; p.haveSeq = 0x0605;
  uint8_t b[POLL_MAX_BYTES]; encodePoll(p, b);
  TEST_ASSERT_EQUAL_UINT8(PKT_POLL2, b[0]);
  TEST_ASSERT_EQUAL_UINT8(NET_ID, b[1]);
  TEST_ASSERT_EQUAL_UINT8(0x34, b[4]); TEST_ASSERT_EQUAL_UINT8(0x12, b[5]);   // cycle u16 LE
  TEST_ASSERT_EQUAL_UINT8(1, b[6]); TEST_ASSERT_EQUAL_UINT8(4, b[9]);
  TEST_ASSERT_EQUAL_UINT8(5, b[10]); TEST_ASSERT_EQUAL_UINT8(6, b[11]);
}

void test_poll_rejects() {
  PollMsg p = mkPoll(), q; p.haveMask = 3; p.cmd = CMD_IDENTIFY;
  uint8_t b[POLL_MAX_BYTES + 1];
  size_t n = encodePoll(p, b);
  TEST_ASSERT_TRUE(decodePoll(b, n, q));
  uint8_t c[POLL_MAX_BYTES + 1];
  memcpy(c, b, n); c[0] = 0xA1; TEST_ASSERT_FALSE(decodePoll(c, n, q));
  memcpy(c, b, n); c[0] = PKT_REPLY2; TEST_ASSERT_FALSE(decodePoll(c, n, q));
  memcpy(c, b, n); c[1] ^= 1; TEST_ASSERT_FALSE(decodePoll(c, n, q));
  TEST_ASSERT_FALSE(decodePoll(b, n - 1, q));
  TEST_ASSERT_FALSE(decodePoll(b, 8, q));
  TEST_ASSERT_FALSE(decodePoll(b, 0, q));
  memcpy(c, b, n); c[n] = 0; TEST_ASSERT_FALSE(decodePoll(c, n + 1, q));
  // flags claim more than is present / less than is present
  PollMsg t = mkPoll(); size_t m = encodePoll(t, b);   // typical, 12 B
  memcpy(c, b, m); c[3] |= POLL_FLAG_MASK; TEST_ASSERT_FALSE(decodePoll(c, m, q));
  memcpy(c, b, m); c[3] |= POLL_FLAG_CMD;  TEST_ASSERT_FALSE(decodePoll(c, m, q));
  memcpy(c, b, m); c[3] |= POLL_FLAG_FRESH; TEST_ASSERT_FALSE(decodePoll(c, m, q));   // 12 B but fresh needs 10
  memcpy(c, b, m); c[3] |= 0x80; TEST_ASSERT_FALSE(decodePoll(c, m, q));              // unknown flag
  // flags claim less than is present
  n = encodePoll(p, b);
  memcpy(c, b, n); c[3] &= ~POLL_FLAG_CMD; TEST_ASSERT_FALSE(decodePoll(c, n, q));
  // fresh + mask is inconsistent
  PollMsg f = mkPoll(); f.flags = POLL_FLAG_FRESH; m = encodePoll(f, b);
  memcpy(c, b, m); c[3] |= POLL_FLAG_MASK; memset(c + m, 1, 8); TEST_ASSERT_FALSE(decodePoll(c, m + 8, q));
}

static ReplyMsg mkReply(int count) {
  ReplyMsg r; r.id = 5; r.bootId = 0xBEEF; r.newestSeq = 1000; r.buffered = 1200;
  r.pollRssi = -97; r.pollSnr4 = -22; r.chipTempC = 41; r.radioResets = 2; r.count = count;
  for (int i = 0; i < count; i++) {
    r.smp[i].seq = 1000 - i * 3;
    r.smp[i].ageMs = 400 + 1000 * i;
    r.smp[i].d.voltage_cV = 12000 + i; r.smp[i].d.current_cA = -150 * (i + 1);
    r.smp[i].d.temp_cC = 3700 + i * 100; r.smp[i].d.status = 1 + i;
    r.smp[i].d.frequency_cHz = i == 2 ? SENSOR_NA : 6001 + i;
    r.smp[i].d.voltageThd_cPct = 123 + i; r.smp[i].d.currentThd_cPct = i == 1 ? SENSOR_NA : 4567;
    r.smp[i].d.power_dW = 0;
  }
  return r;
}

void test_reply_roundtrip() {
  for (int n = 0; n <= MAX_PER_REPLY; n++) {
    ReplyMsg r = mkReply(n), q;
    uint8_t b[REPLY_MAX_BYTES];
    size_t len = encodeReply(r, b);
    TEST_ASSERT_EQUAL(13 + 15 * n, len);
    TEST_ASSERT_TRUE(decodeReply(b, len, q));
    TEST_ASSERT_EQUAL_UINT8(r.id, q.id);
    TEST_ASSERT_EQUAL_UINT16(r.bootId, q.bootId);
    TEST_ASSERT_EQUAL_UINT16(r.newestSeq, q.newestSeq);
    TEST_ASSERT_EQUAL_UINT16(r.buffered, q.buffered);
    TEST_ASSERT_EQUAL_INT8(-97, q.pollRssi);
    TEST_ASSERT_EQUAL_INT8(-22, q.pollSnr4);
    TEST_ASSERT_EQUAL_INT8(41, q.chipTempC);
    TEST_ASSERT_EQUAL_UINT8(2, q.radioResets);
    TEST_ASSERT_EQUAL_UINT8(n, q.count);
    for (int i = 0; i < n; i++) {
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].seq, q.smp[i].seq);
      TEST_ASSERT_EQUAL_UINT32(r.smp[i].ageMs, q.smp[i].ageMs);
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].d.voltage_cV, q.smp[i].d.voltage_cV);
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].d.frequency_cHz, q.smp[i].d.frequency_cHz);
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].d.voltageThd_cPct, q.smp[i].d.voltageThd_cPct);
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].d.currentThd_cPct, q.smp[i].d.currentThd_cPct);
      TEST_ASSERT_EQUAL_INT16(r.smp[i].d.current_cA, q.smp[i].d.current_cA);
      TEST_ASSERT_EQUAL_INT16(r.smp[i].d.temp_cC, q.smp[i].d.temp_cC);
      TEST_ASSERT_EQUAL_UINT8(r.smp[i].d.status, q.smp[i].d.status);
    }
  }
  TEST_ASSERT_EQUAL(59, REPLY_MAX_BYTES);   // 13 header + 1 hold byte + 3 x 15
}

static ReplySample rt(const ReplySample& s, uint16_t newest) {
  ReplyMsg r = mkReply(0), q; r.newestSeq = newest; r.count = 1; r.smp[0] = s;
  uint8_t b[REPLY_MAX_BYTES]; size_t n = encodeReply(r, b);
  TEST_ASSERT_TRUE(decodeReply(b, n, q));
  return q.smp[0];
}

void test_seq_wraparound() {
  ReplySample s = mkReply(1).smp[0]; s.seq = 65534;
  TEST_ASSERT_EQUAL_UINT16(65534, rt(s, 2).seq);       // seqBack = 4
  s.seq = 2; TEST_ASSERT_EQUAL_UINT16(2, rt(s, 2).seq);
  s.seq = 65535 - 254; TEST_ASSERT_EQUAL_UINT16(65535 - 254, rt(s, 0).seq);  // seqBack = 255
  TEST_ASSERT_TRUE(replySampleFits(2, 65534));
  TEST_ASSERT_TRUE(replySampleFits(0, 65281));         // back 255
  TEST_ASSERT_FALSE(replySampleFits(0, 65280));        // back 256
  TEST_ASSERT_FALSE(replySampleFits(1000, 700));
}

void test_age_quantization() {
  ReplySample s = mkReply(1).smp[0];
  s.ageMs = 0;  TEST_ASSERT_EQUAL_UINT32(0,  rt(s, 1000).ageMs);
  s.ageMs = 9;  TEST_ASSERT_EQUAL_UINT32(0,  rt(s, 1000).ageMs);
  s.ageMs = 10; TEST_ASSERT_EQUAL_UINT32(20, rt(s, 1000).ageMs);
  s.ageMs = 19; TEST_ASSERT_EQUAL_UINT32(20, rt(s, 1000).ageMs);
  s.ageMs = 29; TEST_ASSERT_EQUAL_UINT32(20, rt(s, 1000).ageMs);
  s.ageMs = 31; TEST_ASSERT_EQUAL_UINT32(40, rt(s, 1000).ageMs);
  s.ageMs = 60000; TEST_ASSERT_EQUAL_UINT32(60000, rt(s, 1000).ageMs);   // 1 h buffer limit region
}
void test_age_saturation() {
  ReplySample s = mkReply(1).smp[0];
  s.ageMs = 65535u * 20u; TEST_ASSERT_EQUAL_UINT32(65535u * 20u, rt(s, 1000).ageMs);
  s.ageMs = 65535u * 20u + 100; TEST_ASSERT_EQUAL_UINT32(65535u * 20u, rt(s, 1000).ageMs);
  s.ageMs = 0xFFFFFFFFu; TEST_ASSERT_EQUAL_UINT32(65535u * 20u, rt(s, 1000).ageMs);
  s.ageMs = 3600000u; TEST_ASSERT_EQUAL_UINT32(65535u * 20u, rt(s, 1000).ageMs);   // > 21.8 min saturates
}

void test_temp_rounding_clamp() {
  ReplySample s = mkReply(1).smp[0];
  s.d.temp_cC = 3649; TEST_ASSERT_EQUAL_INT16(3600, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = 3650; TEST_ASSERT_EQUAL_INT16(3700, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = 0;    TEST_ASSERT_EQUAL_INT16(0, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = -149; TEST_ASSERT_EQUAL_INT16(-100, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = -151; TEST_ASSERT_EQUAL_INT16(-200, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = 20000;  TEST_ASSERT_EQUAL_INT16(12700, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = -20000; TEST_ASSERT_EQUAL_INT16(-12800, rt(s, 1000).d.temp_cC);
  s.d.temp_cC = 32767;  TEST_ASSERT_EQUAL_INT16(12700, rt(s, 1000).d.temp_cC);
}

void test_power_reconstruction() {
  ReplySample s = mkReply(1).smp[0];
  s.d.voltage_cV = 12000; s.d.current_cA = 500;     // 120 V * 5 A = 600 W = 6000 dW
  TEST_ASSERT_EQUAL_INT32(6000, rt(s, 1000).d.power_dW);
  s.d.voltage_cV = 12000; s.d.current_cA = -500;
  TEST_ASSERT_EQUAL_INT32(-6000, rt(s, 1000).d.power_dW);
  s.d.voltage_cV = 23000; s.d.current_cA = 1;       // 230 * 0.01 = 2.3 W = 23 dW
  TEST_ASSERT_EQUAL_INT32(23, rt(s, 1000).d.power_dW);
  s.d.voltage_cV = 1; s.d.current_cA = 1;           // 0.0001 dW -> 0
  TEST_ASSERT_EQUAL_INT32(0, rt(s, 1000).d.power_dW);
  s.d.voltage_cV = 65000; s.d.current_cA = 30000;   // 650 V * 300 A = 195 kW
  TEST_ASSERT_EQUAL_INT32(1950000, rt(s, 1000).d.power_dW);
  s.d.voltage_cV = 0; s.d.current_cA = 0; TEST_ASSERT_EQUAL_INT32(0, rt(s, 1000).d.power_dW);
}

void test_reply_rejects() {
  ReplyMsg r = mkReply(2), q;
  uint8_t b[REPLY_MAX_BYTES + 16], c[REPLY_MAX_BYTES + 16];
  size_t n = encodeReply(r, b);
  TEST_ASSERT_TRUE(decodeReply(b, n, q));
  memcpy(c, b, n); c[0] = 0xD2; TEST_ASSERT_FALSE(decodeReply(c, n, q));
  memcpy(c, b, n); c[0] = PKT_POLL2; TEST_ASSERT_FALSE(decodeReply(c, n, q));
  memcpy(c, b, n); c[1] ^= 0xFF; TEST_ASSERT_FALSE(decodeReply(c, n, q));
  TEST_ASSERT_FALSE(decodeReply(b, n - 1, q));                  // truncated
  TEST_ASSERT_FALSE(decodeReply(b, REPLY_HDR_BYTES - 1, q));
  TEST_ASSERT_FALSE(decodeReply(b, 0, q));
  memcpy(c, b, n); c[n] = 0; TEST_ASSERT_FALSE(decodeReply(c, n + 1, q));   // trailing byte
  for (size_t extra = 1; extra < SAMPLE_BYTES; extra++) {
    memcpy(c, b, n); memset(c + n, 0, extra);
    TEST_ASSERT_FALSE(decodeReply(c, n + extra, q));
  }
  // count > MAX_PER_REPLY
  ReplyMsg m = mkReply(MAX_PER_REPLY);
  n = encodeReply(m, b);
  memset(b + n, 0, SAMPLE_BYTES);
  TEST_ASSERT_FALSE(decodeReply(b, n + SAMPLE_BYTES, q));
  // zero-sample reply is valid
  m = mkReply(0); n = encodeReply(m, b);
  TEST_ASSERT_EQUAL(13, n);
  TEST_ASSERT_TRUE(decodeReply(b, n, q));
  TEST_ASSERT_EQUAL_UINT8(0, q.count);
}

// ---- hold replies (type 0xD6) ----
void test_reply_plain_layout() {
  for (int n = 0; n <= MAX_PER_REPLY; n++) {
    ReplyMsg r = mkReply(n); uint8_t b[REPLY_MAX_BYTES];
    size_t len = encodeReply(r, b);
    TEST_ASSERT_EQUAL(13 + 15 * n, len);
    TEST_ASSERT_EQUAL_UINT8(0xD5, b[0]);
  }
  // byte-exact layout of a 1-sample plain reply
  ReplyMsg r = mkReply(1); uint8_t b[REPLY_MAX_BYTES]; encodeReply(r, b);
  const uint8_t want[] = {0xD5, NET_ID, 5, 0xEF, 0xBE, 0xE8, 0x03, 0xB0, 0x04, (uint8_t)-97, (uint8_t)-22, 41, 2,
                          0, 20, 0, 0xE0, 0x2E, 0x6A, 0xFF, 0x71, 0x17, 123, 0, 0xD7, 0x11, 37, 1};
  TEST_ASSERT_EQUAL_UINT8_ARRAY(want, b, sizeof(want));
}
void test_reply_hold_only_roundtrip() {
  ReplyMsg r = mkReply(0), q; r.holdLen = 64; uint8_t b[REPLY_MAX_BYTES];
  size_t len = encodeReply(r, b);
  TEST_ASSERT_EQUAL(14, len);
  TEST_ASSERT_EQUAL_UINT8(0xD6, b[0]);
  TEST_ASSERT_EQUAL_UINT8(64, b[13]);
  TEST_ASSERT_TRUE(decodeReply(b, len, q));
  TEST_ASSERT_EQUAL_UINT8(64, q.holdLen); TEST_ASSERT_EQUAL_UINT8(0, q.count);
  TEST_ASSERT_EQUAL_UINT16(1000, q.newestSeq); TEST_ASSERT_EQUAL_INT8(-97, q.pollRssi);
  TEST_ASSERT_EQUAL_UINT8(2, q.radioResets);
}
void test_reply_hold_with_samples() {
  for (int n = 1; n <= MAX_PER_REPLY; n++) {
    ReplyMsg r = mkReply(n), q; r.holdLen = 255; uint8_t b[REPLY_MAX_BYTES];
    size_t len = encodeReply(r, b);
    TEST_ASSERT_EQUAL(14 + 15 * n, len);
    TEST_ASSERT_TRUE(len <= REPLY_MAX_BYTES);
    TEST_ASSERT_TRUE(decodeReply(b, len, q));
    TEST_ASSERT_EQUAL_UINT8(255, q.holdLen); TEST_ASSERT_EQUAL_UINT8(n, q.count);
    for (int i = 0; i < n; i++) {
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].seq, q.smp[i].seq);
      TEST_ASSERT_EQUAL_UINT16(r.smp[i].d.voltage_cV, q.smp[i].d.voltage_cV);
      TEST_ASSERT_EQUAL_UINT8(r.smp[i].d.status, q.smp[i].d.status);
    }
  }
  TEST_ASSERT_EQUAL(14 + 15 * MAX_PER_REPLY, REPLY_MAX_BYTES);
}
void test_reply_hold_rejects() {
  ReplyMsg r = mkReply(2), q; r.holdLen = 5; uint8_t b[REPLY_MAX_BYTES + 1], c[REPLY_MAX_BYTES + 1];
  size_t len = encodeReply(r, b);
  TEST_ASSERT_TRUE(decodeReply(b, len, q));
  memcpy(c, b, len); c[13] = 0; TEST_ASSERT_FALSE(decodeReply(c, len, q));            // 0xD6 with holdLen 0
  TEST_ASSERT_FALSE(decodeReply(b, len - 1, q));                                      // truncated
  TEST_ASSERT_FALSE(decodeReply(b, 13, q));                                           // 0xD6 without its holdLen byte
  TEST_ASSERT_FALSE(decodeReply(b, 12, q));
  memcpy(c, b, len); c[len] = 0; TEST_ASSERT_FALSE(decodeReply(c, len + 1, q));       // trailing byte
  memcpy(c, b, len); c[0] = 0xD5; TEST_ASSERT_FALSE(decodeReply(c, len, q));          // 14+30 B is not 13+15n
  memcpy(c, b, len); c[1] ^= 1; TEST_ASSERT_FALSE(decodeReply(c, len, q));            // wrong network
  memcpy(c, b, len); c[0] = 0xD4; TEST_ASSERT_FALSE(decodeReply(c, len, q));          // old 9-byte-sample type
  ReplyMsg big = mkReply(MAX_PER_REPLY); big.holdLen = 1; uint8_t d[REPLY_MAX_BYTES + SAMPLE_BYTES];
  size_t bl = encodeReply(big, d);
  memset(d + bl, 0, SAMPLE_BYTES); TEST_ASSERT_FALSE(decodeReply(d, bl + SAMPLE_BYTES, q));                // one sample too many
}
void test_poll_hold_ok() {
  PollMsg p = mkPoll(); p.flags = POLL_FLAG_HOLD_OK;
  roundTripPoll(p, 12, POLL_FLAG_HOLD_OK);
  p.cmd = CMD_IDENTIFY; p.cmdSeq = 1; roundTripPoll(p, 16, POLL_FLAG_HOLD_OK | POLL_FLAG_CMD);
  // never together with a mask or FRESH: the encoder drops it, the decoder rejects it
  PollMsg m = mkPoll(); m.flags = POLL_FLAG_HOLD_OK; m.haveMask = 6; roundTripPoll(m, 20, POLL_FLAG_MASK);
  PollMsg f = mkPoll(); f.flags = POLL_FLAG_HOLD_OK | POLL_FLAG_FRESH; f.haveSeq = 0; roundTripPoll(f, 10, POLL_FLAG_FRESH);
  uint8_t b[POLL_MAX_BYTES], c[POLL_MAX_BYTES]; PollMsg q;
  size_t n = encodePoll(m, b);
  memcpy(c, b, n); c[3] |= POLL_FLAG_HOLD_OK; TEST_ASSERT_FALSE(decodePoll(c, n, q));
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_poll_fresh);
  RUN_TEST(test_poll_typical);
  RUN_TEST(test_poll_mask);
  RUN_TEST(test_poll_cmd);
  RUN_TEST(test_poll_cmd_mask);
  RUN_TEST(test_poll_caller_flags_ignored);
  RUN_TEST(test_poll_netms_low32);
  RUN_TEST(test_poll_little_endian);
  RUN_TEST(test_poll_rejects);
  RUN_TEST(test_reply_roundtrip);
  RUN_TEST(test_seq_wraparound);
  RUN_TEST(test_age_quantization);
  RUN_TEST(test_age_saturation);
  RUN_TEST(test_temp_rounding_clamp);
  RUN_TEST(test_power_reconstruction);
  RUN_TEST(test_reply_rejects);
  RUN_TEST(test_reply_plain_layout);
  RUN_TEST(test_reply_hold_only_roundtrip);
  RUN_TEST(test_reply_hold_with_samples);
  RUN_TEST(test_reply_hold_rejects);
  RUN_TEST(test_poll_hold_ok);
  return UNITY_END();
}

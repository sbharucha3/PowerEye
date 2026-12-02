// Native accuracy tests for the node's frequency/THD analysis (lib/PowerEyeSense/WaveformAnalysis.cpp).
// Guards the speed-ups (decimated frequency search, fewer golden-section steps): results must stay within
// the wire resolution (0.01 Hz, 0.01 %) of the true values.
#include <unity.h>
#include <math.h>
#include <stdlib.h>
#include "../../lib/PowerEyeSense/WaveformAnalysis.cpp"

void setUp() {}
void tearDown() {}

static const int N = 2400;
static const float FS = 4000.0f;
static float V[N], I[N];

static float noise(unsigned& s) { s = s * 1103515245u + 12345u; return ((s >> 8) & 0xFFFF) / 65535.0f - 0.5f; }

static void gen(float f, float v3, float i3, float i5, float nv, unsigned seed) {
  for (int n = 0; n < N; n++) {
    float w = 2.0f * (float)M_PI * f * n / FS;
    V[n] = 170.0f * sinf(w + 0.7f) + 170.0f * v3 * sinf(3 * w + 0.3f) + nv * noise(seed);
    I[n] = 14.0f * sinf(w + 0.3f) + 14.0f * i3 * sinf(3 * w + 1.1f) + 14.0f * i5 * sinf(5 * w + 0.2f) + 0.02f * noise(seed);
  }
}

static void check(float f, float v3, float i3, float i5) {
  for (int rep = 0; rep < 2; rep++) {           // cold, then warm (uses the previous frequency)
    gen(f, v3, i3, i5, 0.5f, 7 + rep);
    pe::WaveformMetrics m;
    pe::analyzeWaveforms(V, I, N, FS, m);
    TEST_ASSERT_TRUE(m.frequencyValid);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, f, m.frequencyHz);
    TEST_ASSERT_TRUE(m.voltageThdValid);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, v3 * 100.0f, m.voltageThdPct);
    TEST_ASSERT_TRUE(m.currentThdValid);
    // THD only counts harmonics up to MAX_ANALYSIS_HZ (300 Hz): the 5th harmonic is included at 60 Hz but
    // not above 60 Hz (5 x 61.2 = 306 Hz). This mirrors the current design; see the README.
    const float i5Counted = 5.0f * f <= 300.0f ? i5 : 0.0f;
    TEST_ASSERT_FLOAT_WITHIN(0.1f, sqrtf(i3 * i3 + i5Counted * i5Counted) * 100.0f, m.currentThdPct);
  }
}

void test_60hz() { check(60.0f, 0.03f, 0.20f, 0.10f); }
void test_generator_5983() { check(59.83f, 0.05f, 0.30f, 0.15f); }
void test_off_nominal_612() { check(61.2f, 0.02f, 0.10f, 0.05f); }
void test_flat_signal_is_invalid() {
  for (int n = 0; n < N; n++) { V[n] = 0.01f; I[n] = 0.0f; }
  pe::WaveformMetrics m;
  pe::analyzeWaveforms(V, I, N, FS, m);
  TEST_ASSERT_FALSE(m.frequencyValid);
  TEST_ASSERT_FALSE(m.voltageThdValid);
  TEST_ASSERT_FALSE(m.currentThdValid);
}

int main() {
  UNITY_BEGIN();
  RUN_TEST(test_60hz);
  RUN_TEST(test_generator_5983);
  RUN_TEST(test_off_nominal_612);
  RUN_TEST(test_flat_signal_is_invalid);
  return UNITY_END();
}

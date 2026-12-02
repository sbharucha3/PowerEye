#include "WaveformAnalysis.h"

#include <math.h>
#include <stdlib.h>

namespace pe {
namespace {

constexpr int MAX_HARMONICS = 15;
constexpr int MAX_PARAMETERS = 2 * MAX_HARMONICS + 1;
constexpr int MAX_SAMPLES = 4096;
constexpr float TWO_PI = 6.28318530718f;
constexpr float MAX_ANALYSIS_HZ = 300.0f;
constexpr float MIN_VOLTAGE_PEAK = 0.5f;
constexpr float MIN_CURRENT_FUNDAMENTAL_RMS = 0.01f;
constexpr float COLD_SEARCH_HALF_WIDTH_HZ = 0.25f;
constexpr float SEARCH_PASS2_FRACTION = 0.2f;
constexpr float WIDE_SEARCH_PERCENT = 2.0f;

// The frequency search fits only the fundamental, so it runs on a 4x decimated copy (4-sample averages: a mild
// low-pass that keeps the fundamental and stops harmonics aliasing). Same window length, so the same frequency
// resolution, at a quarter of the cost. The harmonic (THD) fit still uses every sample.
constexpr int SEARCH_DECIMATION = 4;
// Work buffers live on the heap and are allocated on first use, so firmware that links this library but never
// analyses (the hub) does not pay ~10 KB of RAM for them.
float (*normal)[MAX_PARAMETERS] = nullptr;           // [MAX_PARAMETERS][MAX_PARAMETERS]
float (*augmented)[MAX_PARAMETERS + 2] = nullptr;    // [MAX_PARAMETERS][MAX_PARAMETERS + 2]
float* decimated = nullptr;                          // [MAX_SAMPLES / SEARCH_DECIMATION]
bool ensureBuffers() {
  if (!normal) normal = (float (*)[MAX_PARAMETERS])malloc(sizeof(float) * MAX_PARAMETERS * MAX_PARAMETERS);
  if (!augmented) augmented = (float (*)[MAX_PARAMETERS + 2])malloc(sizeof(float) * MAX_PARAMETERS * (MAX_PARAMETERS + 2));
  if (!decimated) decimated = (float*)malloc(sizeof(float) * (MAX_SAMPLES / SEARCH_DECIMATION));
  return normal && augmented && decimated;
}
float previousFrequency = 0.0f;

int buildNormal(float frequency, int harmonics, const float* x1, const float* x2,
                int sampleCount, float sampleRate, float* rhs1, float* rhs2) {
  const int p = 2 * harmonics + 1;
  for (int a = 0; a < p; a++) {
    rhs1[a] = 0.0f;
    if (rhs2) rhs2[a] = 0.0f;
    for (int b = 0; b < p; b++) normal[a][b] = 0.0f;
  }

  float sinStep[MAX_HARMONICS + 1], cosStep[MAX_HARMONICS + 1];
  float sinValue[MAX_HARMONICS + 1], cosValue[MAX_HARMONICS + 1];
  const float w = TWO_PI * frequency / sampleRate;
  for (int h = 1; h <= harmonics; h++) {
    sinStep[h] = sinf(h * w);
    cosStep[h] = cosf(h * w);
    sinValue[h] = 0.0f;
    cosValue[h] = 1.0f;
  }

  float basis[MAX_PARAMETERS];
  for (int n = 0; n < sampleCount; n++) {
    basis[0] = 1.0f;
    for (int h = 1; h <= harmonics; h++) {
      basis[2 * h - 1] = sinValue[h];
      basis[2 * h] = cosValue[h];
    }

    for (int a = 0; a < p; a++) {
      const float ba = basis[a];
      rhs1[a] += ba * x1[n];
      if (rhs2) rhs2[a] += ba * x2[n];
      for (int b = a; b < p; b++) normal[a][b] += ba * basis[b];
    }

    for (int h = 1; h <= harmonics; h++) {
      const float nextSin = sinValue[h] * cosStep[h] + cosValue[h] * sinStep[h];
      const float nextCos = cosValue[h] * cosStep[h] - sinValue[h] * sinStep[h];
      sinValue[h] = nextSin;
      cosValue[h] = nextCos;
    }
  }

  for (int a = 0; a < p; a++)
    for (int b = 0; b < a; b++) normal[a][b] = normal[b][a];
  return p;
}

bool solveNormal(int p, const float* rhs1, const float* rhs2, float* x1, float* x2) {
  const int width = p + 2;
  for (int a = 0; a < p; a++) {
    for (int b = 0; b < p; b++) augmented[a][b] = normal[a][b];
    augmented[a][p] = rhs1[a];
    augmented[a][p + 1] = rhs2 ? rhs2[a] : 0.0f;
  }

  for (int col = 0; col < p; col++) {
    int pivot = col;
    float best = fabsf(augmented[col][col]);
    for (int row = col + 1; row < p; row++) {
      const float value = fabsf(augmented[row][col]);
      if (value > best) { best = value; pivot = row; }
    }
    if (best < 1e-9f) return false;
    if (pivot != col) {
      for (int k = 0; k < width; k++) {
        const float value = augmented[col][k];
        augmented[col][k] = augmented[pivot][k];
        augmented[pivot][k] = value;
      }
    }
    for (int row = col + 1; row < p; row++) {
      const float factor = augmented[row][col] / augmented[col][col];
      for (int k = col; k < width; k++) augmented[row][k] -= factor * augmented[col][k];
    }
  }

  for (int rhs = 0; rhs < 2; rhs++) {
    float* solution = rhs == 0 ? x1 : x2;
    if (!solution) continue;
    for (int row = p - 1; row >= 0; row--) {
      float sum = augmented[row][p + rhs];
      for (int k = row + 1; k < p; k++) sum -= augmented[row][k] * solution[k];
      solution[row] = sum / augmented[row][row];
    }
  }
  return true;
}

float sineFitError(float frequency, const float* samples, int sampleCount,
                   float sampleRate) {
  float rhs[3], coefficients[3];
  buildNormal(frequency, 1, samples, nullptr, sampleCount, sampleRate, rhs, nullptr);
  if (!solveNormal(3, rhs, nullptr, coefficients, nullptr)) return 1e30f;

  const float w = TWO_PI * frequency / sampleRate;
  const float sinStep = sinf(w), cosStep = cosf(w);
  float sinValue = 0.0f, cosValue = 1.0f, error = 0.0f;
  for (int n = 0; n < sampleCount; n++) {
    const float residual = samples[n] -
        (coefficients[0] + coefficients[1] * sinValue + coefficients[2] * cosValue);
    error += residual * residual;
    const float nextSin = sinValue * cosStep + cosValue * sinStep;
    const float nextCos = cosValue * cosStep - sinValue * sinStep;
    sinValue = nextSin;
    cosValue = nextCos;
  }
  return error;
}

float refineWide(float frequency, const float* samples, int sampleCount, float sampleRate) {
  float left = frequency * (1.0f - WIDE_SEARCH_PERCENT / 100.0f);
  float right = frequency * (1.0f + WIDE_SEARCH_PERCENT / 100.0f);
  if (left < 1.0f) left = 1.0f;
  if (right > MAX_ANALYSIS_HZ) right = MAX_ANALYSIS_HZ;
  constexpr float goldenRatio = 0.6180339887f;
  float c = right - goldenRatio * (right - left);
  float d = left + goldenRatio * (right - left);
  float fc = sineFitError(c, samples, sampleCount, sampleRate);
  float fd = sineFitError(d, samples, sampleCount, sampleRate);
  for (int iteration = 0; iteration < 16; iteration++) {   // +/-2% narrowed to ~0.002 Hz
    if (fc < fd) {
      right = d; d = c; fd = fc; c = right - goldenRatio * (right - left);
      fc = sineFitError(c, samples, sampleCount, sampleRate);
    } else {
      left = c; c = d; fc = fd; d = left + goldenRatio * (right - left);
      fd = sineFitError(d, samples, sampleCount, sampleRate);
    }
  }
  return 0.5f * (left + right);
}

bool parabolicStep(float center, float halfWidth, const float* samples, int sampleCount,
                   float sampleRate, float& result) {
  const float left = sineFitError(center - halfWidth, samples, sampleCount, sampleRate);
  const float middle = sineFitError(center, samples, sampleCount, sampleRate);
  const float right = sineFitError(center + halfWidth, samples, sampleCount, sampleRate);
  const float denominator = left - 2.0f * middle + right;
  if (!(denominator > 0.0f) || middle > left || middle > right) return false;
  result = center + 0.5f * halfWidth * (left - right) / denominator;
  return true;
}

float refineFrequency(float start, float zeroCrossFrequency, const float* samples,
                      int sampleCount, float sampleRate) {
  float first;
  const bool warm = previousFrequency > 0.0f &&
                    fabsf(previousFrequency - zeroCrossFrequency) < 0.3f;
  const float center = warm ? previousFrequency : start;
  const float halfWidth = warm ? 0.08f : COLD_SEARCH_HALF_WIDTH_HZ;
  if (!parabolicStep(center, halfWidth, samples, sampleCount, sampleRate, first))
    return refineWide(zeroCrossFrequency, samples, sampleCount, sampleRate);

  float second;
  if (parabolicStep(first, halfWidth * SEARCH_PASS2_FRACTION,
                    samples, sampleCount, sampleRate, second)) return second;
  return first;
}

}  // namespace

void analyzeWaveforms(const float* voltage, const float* current, int sampleCount,
                      float samplesPerSecond, WaveformMetrics& result) {
  result = {};
  if (!voltage || !current || sampleCount < 20 || sampleCount > MAX_SAMPLES ||
      !(samplesPerSecond > 0.0f)) return;

  float mean = 0.0f, peak = 0.0f;
  for (int n = 0; n < sampleCount; n++) mean += voltage[n];
  mean /= sampleCount;
  for (int n = 0; n < sampleCount; n++) {
    const float value = fabsf(voltage[n] - mean);
    if (value > peak) peak = value;
  }
  if (peak < MIN_VOLTAGE_PEAK) return;

  const float hysteresis = 0.05f * peak;
  int crossingCount = 0;
  float firstCrossing = 0.0f, lastCrossing = 0.0f;   // only the span and the count are needed
  bool armed = false;
  for (int n = 0; n < sampleCount; n++) {
    const float value = voltage[n] - mean;
    if (value < -hysteresis) armed = true;
    else if (armed && value >= 0.0f && n > 0) {
      const float previous = voltage[n - 1] - mean;
      const float denominator = value - previous;
      if (denominator > 0.0f) {
        lastCrossing = (float)(n - 1) - previous / denominator;
        if (crossingCount == 0) firstCrossing = lastCrossing;
        crossingCount++;
      }
      armed = false;
    }
  }
  if (crossingCount < 2) return;

  const float span = lastCrossing - firstCrossing;
  if (!(span > 0.0f)) return;
  const float zeroCrossFrequency =
      (float)(crossingCount - 1) * samplesPerSecond / span;
  if (zeroCrossFrequency < 1.0f || zeroCrossFrequency > MAX_ANALYSIS_HZ) return;

  if (!ensureBuffers()) return;
  const int decimatedCount = sampleCount / SEARCH_DECIMATION;
  for (int k = 0; k < decimatedCount; k++) {
    float sum = 0.0f;
    for (int j = 0; j < SEARCH_DECIMATION; j++) sum += voltage[k * SEARCH_DECIMATION + j];
    decimated[k] = sum * (1.0f / SEARCH_DECIMATION);
  }
  // A 4-sample average delays the signal but does not change its frequency; the fit only uses the frequency.
  const float frequency = refineFrequency(zeroCrossFrequency, zeroCrossFrequency, decimated, decimatedCount,
                                          samplesPerSecond / SEARCH_DECIMATION);
  if (!(frequency >= 1.0f && frequency <= MAX_ANALYSIS_HZ)) return;
  previousFrequency = frequency;
  result.frequencyHz = frequency;
  result.frequencyValid = true;

  int harmonics = MAX_HARMONICS;
  const int reliable = (int)(MAX_ANALYSIS_HZ / frequency);
  int belowNyquist = (int)((0.5f * samplesPerSecond) / frequency);
  if ((float)belowNyquist * frequency >= 0.5f * samplesPerSecond) belowNyquist--;
  const int fitLimit = (sampleCount - 1) / 2;
  if (reliable < harmonics) harmonics = reliable;
  if (belowNyquist < harmonics) harmonics = belowNyquist;
  if (fitLimit < harmonics) harmonics = fitLimit;
  if (harmonics < 1) return;

  float rhsVoltage[MAX_PARAMETERS], rhsCurrent[MAX_PARAMETERS];
  float voltageCoefficients[MAX_PARAMETERS], currentCoefficients[MAX_PARAMETERS];
  const int parameters = buildNormal(frequency, harmonics, voltage, current,
                                     sampleCount, samplesPerSecond,
                                     rhsVoltage, rhsCurrent);
  if (!solveNormal(parameters, rhsVoltage, rhsCurrent,
                   voltageCoefficients, currentCoefficients)) return;

  float voltageHarmonicsSquared = 0.0f, currentHarmonicsSquared = 0.0f;
  float voltageFundamental = 0.0f, currentFundamental = 0.0f;
  for (int h = 1; h <= harmonics; h++) {
    const float voltageHarmonic = hypotf(voltageCoefficients[2 * h - 1],
                                         voltageCoefficients[2 * h]) * 0.70710678f;
    const float currentHarmonic = hypotf(currentCoefficients[2 * h - 1],
                                         currentCoefficients[2 * h]) * 0.70710678f;
    if (h == 1) {
      voltageFundamental = voltageHarmonic;
      currentFundamental = currentHarmonic;
    } else {
      voltageHarmonicsSquared += voltageHarmonic * voltageHarmonic;
      currentHarmonicsSquared += currentHarmonic * currentHarmonic;
    }
  }

  if (voltageFundamental > MIN_VOLTAGE_PEAK * 0.5f) {
    result.voltageThdPct = sqrtf(voltageHarmonicsSquared) / voltageFundamental * 100.0f;
    result.voltageThdValid = isfinite(result.voltageThdPct);
  }
  if (currentFundamental > MIN_CURRENT_FUNDAMENTAL_RMS) {
    result.currentThdPct = sqrtf(currentHarmonicsSquared) / currentFundamental * 100.0f;
    result.currentThdValid = isfinite(result.currentThdPct);
  }
}

}  // namespace pe

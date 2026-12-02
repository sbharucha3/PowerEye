#pragma once

namespace pe {

struct WaveformMetrics {
  bool frequencyValid;
  bool voltageThdValid;
  bool currentThdValid;
  float frequencyHz;
  float voltageThdPct;
  float currentThdPct;
};

void analyzeWaveforms(const float* voltage, const float* current, int sampleCount,
                      float samplesPerSecond, WaveformMetrics& result);

}  // namespace pe

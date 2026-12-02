#pragma once
// Sample structures shared by node, hub and the pure (natively tested) logic headers.
#include <stdint.h>

// ---------- Sensor payload, stored as scaled integers to keep packets small ----------
#define SENSOR_NA 0xFFFF          // frequency / THD not available (no input, fit failed)
struct __attribute__((packed)) SensorData {
  uint16_t voltage_cV;    // volts   x 100
  int16_t  current_cA;    // amps    x 100
  int32_t  power_dW;      // watts   x 10
  int16_t  temp_cC;       // deg C   x 100
  uint16_t frequency_cHz;   // Hz      x 100; SENSOR_NA when unavailable
  uint16_t voltageThd_cPct; // percent x 100; SENSOR_NA when unavailable
  uint16_t currentThd_cPct; // percent x 100; SENSOR_NA when unavailable
  uint8_t  status;        // your status / fault bit flags
};

// Node-side history entry
struct Stored {
  uint16_t   seq;
  uint32_t   tLocalMs;    // node's own clock when sampled
  SensorData d;
};

#pragma once

#include <stdint.h>

namespace giga_learning {

// The GIGA analogRead() reference documents resolutions through 16 bits. This
// lesson uses 12 bits, but the validation boundary rejects impossible shifts
// before it computes the largest representable code.
constexpr int MIN_ADC_RESOLUTION_BITS = 1;
constexpr int MAX_ADC_RESOLUTION_BITS = 16;

enum class AdcSampleStatus : uint8_t {
  Valid,
  ReadError,
  OutOfRange,
  InvalidResolution
};

struct ValidatedAdcSample {
  int raw_code;
  AdcSampleStatus status;
};

// Keep raw_code signed at this boundary. ArduinoCore-mbed uses -1 to report an
// invalid analog pin; converting that result to an unsigned type first would
// turn the error into an apparently large measurement.
ValidatedAdcSample validateAdcSample(int raw_code, int resolution_bits);

const char* adcSampleStatusName(AdcSampleStatus status);

}  // namespace giga_learning

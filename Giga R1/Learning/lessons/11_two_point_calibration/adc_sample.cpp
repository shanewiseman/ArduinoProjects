#include "adc_sample.h"

namespace giga_learning {

ValidatedAdcSample validateAdcSample(int raw_code, int resolution_bits) {
  if (resolution_bits < MIN_ADC_RESOLUTION_BITS ||
      resolution_bits > MAX_ADC_RESOLUTION_BITS) {
    return {raw_code, AdcSampleStatus::InvalidResolution};
  }

  if (raw_code < 0) {
    return {raw_code, AdcSampleStatus::ReadError};
  }

  const uint32_t maximum_code =
      (UINT32_C(1) << resolution_bits) - UINT32_C(1);
  if (static_cast<uint32_t>(raw_code) > maximum_code) {
    return {raw_code, AdcSampleStatus::OutOfRange};
  }

  return {raw_code, AdcSampleStatus::Valid};
}

const char* adcSampleStatusName(AdcSampleStatus status) {
  switch (status) {
    case AdcSampleStatus::Valid:
      return "VALID";
    case AdcSampleStatus::ReadError:
      return "READ_ERROR";
    case AdcSampleStatus::OutOfRange:
      return "OUT_OF_RANGE";
    case AdcSampleStatus::InvalidResolution:
      return "INVALID_RESOLUTION";
  }

  return "INVALID_STATUS";
}

}  // namespace giga_learning

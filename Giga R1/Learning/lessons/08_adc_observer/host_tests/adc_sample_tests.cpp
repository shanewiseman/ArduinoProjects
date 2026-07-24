#include "../adc_sample.h"

#include <iostream>

using giga_learning::AdcSampleStatus;
using giga_learning::ValidatedAdcSample;
using giga_learning::adcSampleStatusName;
using giga_learning::validateAdcSample;

namespace {

int failureCount = 0;

void expectSample(const ValidatedAdcSample& actual,
                  int expectedRawCode,
                  AdcSampleStatus expectedStatus,
                  const char* scenario) {
  if (actual.raw_code == expectedRawCode && actual.status == expectedStatus) {
    return;
  }

  ++failureCount;
  std::cerr << "FAIL: " << scenario << " expected_raw=" << expectedRawCode
            << " actual_raw=" << actual.raw_code
            << " expected_status=" << adcSampleStatusName(expectedStatus)
            << " actual_status=" << adcSampleStatusName(actual.status) << '\n';
}

void testSignedReadErrorIsPreserved() {
  expectSample(validateAdcSample(-1, 12), -1, AdcSampleStatus::ReadError,
               "negative core return remains an error");
}

void testTwelveBitBoundaries() {
  expectSample(validateAdcSample(0, 12), 0, AdcSampleStatus::Valid,
               "zero is a valid twelve-bit code");
  expectSample(validateAdcSample(4095, 12), 4095, AdcSampleStatus::Valid,
               "4095 is the largest twelve-bit code");
  expectSample(validateAdcSample(4096, 12), 4096,
               AdcSampleStatus::OutOfRange,
               "4096 is outside a twelve-bit code range");
}

void testInvalidResolutionIsRejectedBeforeRangeMath() {
  expectSample(validateAdcSample(0, 0), 0,
               AdcSampleStatus::InvalidResolution,
               "zero resolution is invalid");
  expectSample(validateAdcSample(0, -1), 0,
               AdcSampleStatus::InvalidResolution,
               "negative resolution is invalid");
  expectSample(validateAdcSample(0, 17), 0,
               AdcSampleStatus::InvalidResolution,
               "resolution above GIGA documented maximum is invalid");
}

}  // namespace

int main() {
  testSignedReadErrorIsPreserved();
  testTwelveBitBoundaries();
  testInvalidResolutionIsRejectedBeforeRangeMath();

  if (failureCount != 0) {
    std::cerr << failureCount << " ADC sample test(s) failed\n";
    return 1;
  }

  std::cout << "All ADC sample tests passed\n";
  return 0;
}

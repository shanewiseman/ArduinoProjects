#ifndef GIGA_LEARNING_LINEAR_CALIBRATION_H
#define GIGA_LEARNING_LINEAR_CALIBRATION_H

#include <cstdint>

namespace giga_learning {

struct LinearCalibration {
  std::uint32_t low_code;
  std::uint32_t high_code;
  std::int32_t low_microvolts;
  std::int32_t high_microvolts;
};

enum class CalibrationFault : std::uint8_t {
  None,
  CodePointsNotIncreasing,
  VoltagePointsNotIncreasing,
  NegativeVoltage
};

struct CalibrationValidation {
  bool valid;
  CalibrationFault fault;
};

enum class CalibrationStatus : std::uint8_t {
  Calibrated,
  ClampedLow,
  ClampedHigh,
  InvalidCalibration
};

struct CalibrationResult {
  CalibrationStatus status;
  std::uint32_t code_used;
  std::int32_t microvolts;
};

CalibrationValidation validateCalibration(
    const LinearCalibration& calibration);

CalibrationResult applyCalibration(
    const LinearCalibration& calibration,
    std::uint32_t raw_code);

const char* calibrationFaultName(CalibrationFault fault);
const char* calibrationStatusName(CalibrationStatus status);

}  // namespace giga_learning

#endif

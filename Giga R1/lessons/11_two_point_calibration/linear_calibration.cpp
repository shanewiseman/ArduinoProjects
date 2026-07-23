#include "linear_calibration.h"

#include <cstdint>

namespace giga_learning {

CalibrationValidation validateCalibration(
    const LinearCalibration& calibration) {
  if (calibration.low_microvolts < 0 ||
      calibration.high_microvolts < 0) {
    return CalibrationValidation{false, CalibrationFault::NegativeVoltage};
  }
  if (calibration.high_code <= calibration.low_code) {
    return CalibrationValidation{
        false, CalibrationFault::CodePointsNotIncreasing};
  }
  if (calibration.high_microvolts <= calibration.low_microvolts) {
    return CalibrationValidation{
        false, CalibrationFault::VoltagePointsNotIncreasing};
  }
  return CalibrationValidation{true, CalibrationFault::None};
}

CalibrationResult applyCalibration(
    const LinearCalibration& calibration,
    std::uint32_t raw_code) {
  const CalibrationValidation validation =
      validateCalibration(calibration);
  if (!validation.valid) {
    return CalibrationResult{
        CalibrationStatus::InvalidCalibration, 0, 0};
  }

  CalibrationStatus status = CalibrationStatus::Calibrated;
  std::uint32_t code_used = raw_code;
  if (raw_code < calibration.low_code) {
    code_used = calibration.low_code;
    status = CalibrationStatus::ClampedLow;
  } else if (raw_code > calibration.high_code) {
    code_used = calibration.high_code;
    status = CalibrationStatus::ClampedHigh;
  }

  const std::uint32_t code_span =
      calibration.high_code - calibration.low_code;
  const std::int64_t voltage_span =
      static_cast<std::int64_t>(calibration.high_microvolts) -
      calibration.low_microvolts;
  const std::uint32_t offset_code = code_used - calibration.low_code;

  const std::int64_t numerator =
      static_cast<std::int64_t>(offset_code) * voltage_span;
  const std::int64_t rounded_offset_microvolts =
      (numerator + code_span / 2u) / code_span;
  const std::int64_t result_microvolts =
      static_cast<std::int64_t>(calibration.low_microvolts) +
      rounded_offset_microvolts;

  return CalibrationResult{
      status,
      code_used,
      static_cast<std::int32_t>(result_microvolts)};
}

const char* calibrationFaultName(CalibrationFault fault) {
  switch (fault) {
    case CalibrationFault::None:
      return "NONE";
    case CalibrationFault::CodePointsNotIncreasing:
      return "CODE_POINTS_NOT_INCREASING";
    case CalibrationFault::VoltagePointsNotIncreasing:
      return "VOLTAGE_POINTS_NOT_INCREASING";
    case CalibrationFault::NegativeVoltage:
      return "NEGATIVE_VOLTAGE";
  }
  return "UNKNOWN_FAULT";
}

const char* calibrationStatusName(CalibrationStatus status) {
  switch (status) {
    case CalibrationStatus::Calibrated:
      return "CALIBRATED";
    case CalibrationStatus::ClampedLow:
      return "CLAMPED_LOW";
    case CalibrationStatus::ClampedHigh:
      return "CLAMPED_HIGH";
    case CalibrationStatus::InvalidCalibration:
      return "INVALID_CALIBRATION";
  }
  return "UNKNOWN_STATUS";
}

}  // namespace giga_learning

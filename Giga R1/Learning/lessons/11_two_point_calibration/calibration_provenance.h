#ifndef GIGA_LEARNING_CALIBRATION_PROVENANCE_H
#define GIGA_LEARNING_CALIBRATION_PROVENANCE_H

#include <cstdint>

#include "linear_calibration.h"

namespace giga_learning {

enum class CalibrationProvenance : std::uint8_t {
  NominalPlaceholder,
  Measured
};

enum class ProvenanceCalibrationStatus : std::uint8_t {
  NotMeasured,
  Applied,
  InvalidCalibration,
  InvalidProvenance
};

struct ProvenanceCalibrationResult {
  ProvenanceCalibrationStatus status;
  bool has_value;
  CalibrationResult calibration;
};

// Keep mathematical validity and evidence provenance as separate questions.
// A valid nominal placeholder is useful for comparison, but this gate refuses
// to present it as a measured calibrated value.
ProvenanceCalibrationResult applyProvenanceCalibration(
    const LinearCalibration& calibration,
    CalibrationProvenance provenance,
    std::uint32_t raw_code);

const char* calibrationProvenanceName(CalibrationProvenance provenance);
const char* provenanceCalibrationStatusName(
    ProvenanceCalibrationStatus status);

}  // namespace giga_learning

#endif

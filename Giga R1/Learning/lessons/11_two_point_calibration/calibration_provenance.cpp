#include "calibration_provenance.h"

namespace giga_learning {

ProvenanceCalibrationResult applyProvenanceCalibration(
    const LinearCalibration& calibration,
    CalibrationProvenance provenance,
    std::uint32_t raw_code) {
  if (provenance == CalibrationProvenance::NominalPlaceholder) {
    return ProvenanceCalibrationResult{
        ProvenanceCalibrationStatus::NotMeasured,
        false,
        CalibrationResult{
            CalibrationStatus::InvalidCalibration, 0U, 0}};
  }
  if (provenance != CalibrationProvenance::Measured) {
    return ProvenanceCalibrationResult{
        ProvenanceCalibrationStatus::InvalidProvenance,
        false,
        CalibrationResult{
            CalibrationStatus::InvalidCalibration, 0U, 0}};
  }

  const CalibrationResult result =
      applyCalibration(calibration, raw_code);
  if (result.status == CalibrationStatus::InvalidCalibration) {
    return ProvenanceCalibrationResult{
        ProvenanceCalibrationStatus::InvalidCalibration,
        false,
        result};
  }
  return ProvenanceCalibrationResult{
      ProvenanceCalibrationStatus::Applied, true, result};
}

const char* calibrationProvenanceName(CalibrationProvenance provenance) {
  switch (provenance) {
    case CalibrationProvenance::NominalPlaceholder:
      return "NOMINAL_PLACEHOLDER";
    case CalibrationProvenance::Measured:
      return "MEASURED";
  }
  return "INVALID_PROVENANCE";
}

const char* provenanceCalibrationStatusName(
    ProvenanceCalibrationStatus status) {
  switch (status) {
    case ProvenanceCalibrationStatus::NotMeasured:
      return "NOT_MEASURED";
    case ProvenanceCalibrationStatus::Applied:
      return "APPLIED";
    case ProvenanceCalibrationStatus::InvalidCalibration:
      return "INVALID_CALIBRATION";
    case ProvenanceCalibrationStatus::InvalidProvenance:
      return "INVALID_PROVENANCE";
  }
  return "UNKNOWN_STATUS";
}

}  // namespace giga_learning

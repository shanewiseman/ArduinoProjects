#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

#include "calibration_provenance.h"
#include "linear_calibration.h"

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

void testValidation() {
  using giga_learning::CalibrationFault;
  using giga_learning::LinearCalibration;

  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 300, 200000, 700000}).valid,
         "increasing code and voltage points must be valid");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 100, 200000, 700000}).fault ==
             CalibrationFault::CodePointsNotIncreasing,
         "equal code points must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{300, 100, 200000, 700000}).fault ==
             CalibrationFault::CodePointsNotIncreasing,
         "reversed code points must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 300, 700000, 700000}).fault ==
             CalibrationFault::VoltagePointsNotIncreasing,
         "equal voltage points must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 300, 700000, 200000}).fault ==
             CalibrationFault::VoltagePointsNotIncreasing,
         "reversed voltage points must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 300, -1, 700000}).fault ==
             CalibrationFault::NegativeVoltage,
         "negative low voltage must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 300, 0, -1}).fault ==
             CalibrationFault::NegativeVoltage,
         "negative high voltage must be rejected");
  expect(giga_learning::validateCalibration(
             LinearCalibration{100, 100, -1, -1}).fault ==
             CalibrationFault::NegativeVoltage,
         "negative voltage must have precedence when faults coexist");
}

void testEndpointsAndLinearInterior() {
  const giga_learning::LinearCalibration calibration{
      100, 300, 200000, 700000};

  const auto low = giga_learning::applyCalibration(calibration, 100);
  expect(low.status == giga_learning::CalibrationStatus::Calibrated,
         "low endpoint must not be called clamped");
  expect(low.microvolts == 200000, "low endpoint must map exactly");

  const auto midpoint = giga_learning::applyCalibration(calibration, 200);
  expect(midpoint.microvolts == 450000, "midpoint must map linearly");

  const auto high = giga_learning::applyCalibration(calibration, 300);
  expect(high.status == giga_learning::CalibrationStatus::Calibrated,
         "high endpoint must not be called clamped");
  expect(high.microvolts == 700000, "high endpoint must map exactly");
}

void testRoundToNearest() {
  const giga_learning::LinearCalibration calibration{0, 4, 0, 10};
  expect(giga_learning::applyCalibration(calibration, 1).microvolts == 3,
         "2.5 microvolts must round upward");
  expect(giga_learning::applyCalibration(calibration, 2).microvolts == 5,
         "exact integer interpolation must remain exact");
  expect(giga_learning::applyCalibration(calibration, 3).microvolts == 8,
         "7.5 microvolts must round upward");
}

void testClampingIsExplicit() {
  const giga_learning::LinearCalibration calibration{
      100, 300, 200000, 700000};

  const auto below = giga_learning::applyCalibration(calibration, 99);
  expect(below.status == giga_learning::CalibrationStatus::ClampedLow,
         "below-range code must say ClampedLow");
  expect(below.code_used == 100 && below.microvolts == 200000,
         "low clamp must use the low calibration point");

  const auto above = giga_learning::applyCalibration(calibration, 301);
  expect(above.status == giga_learning::CalibrationStatus::ClampedHigh,
         "above-range code must say ClampedHigh");
  expect(above.code_used == 300 && above.microvolts == 700000,
         "high clamp must use the high calibration point");
}

void testInvalidCalibrationProducesNoInventedValue() {
  const giga_learning::LinearCalibration invalid{100, 100, 0, 1000};
  const auto result = giga_learning::applyCalibration(invalid, 100);
  expect(result.status ==
             giga_learning::CalibrationStatus::InvalidCalibration,
         "invalid configuration must be visible at application");
  expect(result.code_used == 0 && result.microvolts == 0,
         "invalid configuration placeholders must be deterministic");
}

void testLargestSupportedIntermediateDoesNotOverflow() {
  const giga_learning::LinearCalibration calibration{
      0,
      std::numeric_limits<std::uint32_t>::max(),
      0,
      std::numeric_limits<std::int32_t>::max()};

  const auto high = giga_learning::applyCalibration(
      calibration, std::numeric_limits<std::uint32_t>::max());
  expect(high.microvolts == std::numeric_limits<std::int32_t>::max(),
         "largest endpoint must survive 64-bit intermediate arithmetic");

  const auto middle = giga_learning::applyCalibration(calibration, 0x80000000u);
  expect(middle.microvolts == 1073741824,
         "large interior mapping must round without overflow");
}

void testMonotonicMapping() {
  const giga_learning::LinearCalibration calibration{20, 25, 100, 103};
  std::int32_t previous =
      giga_learning::applyCalibration(calibration, 20).microvolts;
  for (std::uint32_t code = 21; code <= 25; ++code) {
    const std::int32_t current =
        giga_learning::applyCalibration(calibration, code).microvolts;
    expect(current >= previous, "increasing codes must not decrease output");
    previous = current;
  }
}

void testProvenanceGateKeepsNominalAndMeasuredMeaningsSeparate() {
  using giga_learning::CalibrationProvenance;
  using giga_learning::CalibrationStatus;
  using giga_learning::LinearCalibration;
  using giga_learning::ProvenanceCalibrationStatus;

  const LinearCalibration valid{100, 300, 200000, 700000};
  const auto nominal = giga_learning::applyProvenanceCalibration(
      valid, CalibrationProvenance::NominalPlaceholder, 200);
  expect(nominal.status == ProvenanceCalibrationStatus::NotMeasured &&
             !nominal.has_value,
         "nominal placeholder must not become calibrated output");

  const auto measured = giga_learning::applyProvenanceCalibration(
      valid, CalibrationProvenance::Measured, 200);
  expect(measured.status == ProvenanceCalibrationStatus::Applied &&
             measured.has_value,
         "measured valid configuration must be applied");
  expect(measured.calibration.status == CalibrationStatus::Calibrated &&
             measured.calibration.microvolts == 450000,
         "measured gate must preserve the mathematical result");

  const auto clamped = giga_learning::applyProvenanceCalibration(
      valid, CalibrationProvenance::Measured, 99);
  expect(clamped.has_value &&
             clamped.calibration.status == CalibrationStatus::ClampedLow,
         "measured gate must preserve an explicit clamp status");

  const LinearCalibration invalid{100, 100, 0, 1000};
  const auto invalid_configuration =
      giga_learning::applyProvenanceCalibration(
          invalid, CalibrationProvenance::Measured, 100);
  expect(invalid_configuration.status ==
             ProvenanceCalibrationStatus::InvalidCalibration &&
             !invalid_configuration.has_value,
         "measured but invalid configuration must produce no value");

  const auto invalid_provenance =
      giga_learning::applyProvenanceCalibration(
          valid, static_cast<CalibrationProvenance>(99), 200);
  expect(invalid_provenance.status ==
             ProvenanceCalibrationStatus::InvalidProvenance &&
             !invalid_provenance.has_value,
         "unknown provenance must produce no value");
}

void testProvenanceDiagnosticNames() {
  expect(giga_learning::calibrationProvenanceName(
             giga_learning::CalibrationProvenance::NominalPlaceholder) ==
             std::string("NOMINAL_PLACEHOLDER"),
         "nominal provenance name must be stable");
  expect(giga_learning::provenanceCalibrationStatusName(
             giga_learning::ProvenanceCalibrationStatus::NotMeasured) ==
             std::string("NOT_MEASURED"),
         "not-measured status name must be stable");
}

}  // namespace

int main() {
  testValidation();
  testEndpointsAndLinearInterior();
  testRoundToNearest();
  testClampingIsExplicit();
  testInvalidCalibrationProducesNoInventedValue();
  testLargestSupportedIntermediateDoesNotOverflow();
  testMonotonicMapping();
  testProvenanceGateKeepsNominalAndMeasuredMeaningsSeparate();
  testProvenanceDiagnosticNames();
  std::cout << "All linear-calibration tests passed\n";
  return 0;
}

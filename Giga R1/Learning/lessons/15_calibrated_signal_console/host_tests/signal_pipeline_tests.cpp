#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <string>

#include "signal_pipeline.h"

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

bool near(double actual, double expected, double tolerance = 1e-9) {
  return std::fabs(actual - expected) <= tolerance;
}

giga_learning::ValidatedAdcSample validSample(int raw_code) {
  return giga_learning::ValidatedAdcSample{
      raw_code, giga_learning::AdcSampleStatus::Valid};
}

void testConstructionValidatesEveryConfigurationBoundary() {
  const giga_learning::LinearCalibration valid{0U, 1000U, 0, 1000000};
  const giga_learning::LinearCalibration invalid{0U, 0U, 0, 1000000};

  expect(giga_learning::makeSignalPipeline(
             valid, 0.2, 4095U, 4095U, 4095U)
                 .state == giga_learning::SignalPipelineState::Ready,
         "valid configuration must construct a ready pipeline");
  expect(giga_learning::makeSignalPipeline(
             invalid, 0.2, 4095U, 4095U, 4095U)
                 .fault ==
             giga_learning::SignalPipelineFault::InvalidCalibration,
         "invalid calibration must fault construction");
  expect(giga_learning::makeSignalPipeline(
             valid, 0.0, 4095U, 4095U, 4095U)
                 .fault == giga_learning::SignalPipelineFault::
                               InvalidFilterConfiguration,
         "invalid alpha must fault construction");
  expect(giga_learning::makeSignalPipeline(
             valid, 0.2, 0U, 4095U, 4095U)
                 .fault ==
             giga_learning::SignalPipelineFault::InvalidAdcMaximum,
         "zero ADC maximum must fault construction");
  const giga_learning::LinearCalibration outside_adc_range{
      0U, 4096U, 0, 1000000};
  expect(giga_learning::makeSignalPipeline(
             outside_adc_range, 0.2, 4095U, 4095U, 4095U)
                 .fault == giga_learning::SignalPipelineFault::
                               CalibrationOutsideAdcRange,
         "calibration code points must fit the configured ADC range");
  expect(giga_learning::makeSignalPipeline(
             valid, 0.2, 4095U, 0U, 4095U)
                 .fault ==
             giga_learning::SignalPipelineFault::InvalidPwmMaximum,
         "zero PWM maximum must fault construction");
  expect(giga_learning::makeSignalPipeline(
             valid, 0.2, 4095U, 4095U, 0U)
                 .fault ==
             giga_learning::SignalPipelineFault::InvalidDacMaximum,
         "zero DAC maximum must fault construction");
}

void testEndpointsReachBothOutputsFromOneIntent() {
  const giga_learning::LinearCalibration calibration{
      0U, 1000U, 100000, 1100000};

  auto low_model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 255U, 4095U);
  const auto low = giga_learning::processSignalSample(
      low_model, validSample(0));
  expect(low.status == giga_learning::SignalPipelineStepStatus::Applied,
         "valid low endpoint must be applied");
  expect(low.output_action == giga_learning::SignalOutputAction::ApplyNew,
         "accepted input must request one output commit");
  expect(low.has_measurement && low.calibrated_microvolts == 100000,
         "low endpoint must retain calibrated units");
  expect(low.requested_permille == 0U && low.pwm_code == 0U &&
             low.dac_code == 0U,
         "one zero intent must map to both zero output codes");

  auto high_model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 255U, 4095U);
  const auto high = giga_learning::processSignalSample(
      high_model, validSample(1000));
  expect(high.requested_permille == 1000U,
         "high endpoint must normalize to full scale");
  expect(high.pwm_code == 255U && high.dac_code == 4095U,
         "one full-scale intent must honor each adapter maximum");
}

void testKnownFilterResponseDrivesRoundedCodes() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.25, 4095U, 255U, 4095U);

  model = giga_learning::processSignalSample(
              model, validSample(0)).model;
  const auto step = giga_learning::processSignalSample(
      model, validSample(100));

  expect(step.calibrated_microvolts == 1000,
         "second raw endpoint must calibrate before filtering");
  expect(near(step.filtered_microvolts, 250.0),
         "alpha 0.25 must produce the known first step response");
  expect(step.requested_permille == 250U,
         "filtered quarter scale must become one normalized intent");
  expect(step.pwm_code == 64U && step.dac_code == 1024U,
         "each output mapping must use its tested half-up code policy");
}

void testCalibrationClampRemainsVisible() {
  const giga_learning::LinearCalibration calibration{
      100U, 900U, 200000, 3000000};

  auto low_model = giga_learning::makeSignalPipeline(
      calibration, 1.0, 4095U, 4095U, 4095U);
  const auto low = giga_learning::processSignalSample(
      low_model, validSample(99));
  expect(low.calibration_status ==
             giga_learning::CalibrationStatus::ClampedLow,
         "below-fit sample must expose the calibration low clamp");
  expect(low.requested_permille == 0U,
         "calibration low endpoint must normalize to zero");

  auto high_model = giga_learning::makeSignalPipeline(
      calibration, 1.0, 4095U, 4095U, 4095U);
  const auto high = giga_learning::processSignalSample(
      high_model, validSample(901));
  expect(high.calibration_status ==
             giga_learning::CalibrationStatus::ClampedHigh,
         "above-fit sample must expose the calibration high clamp");
  expect(high.requested_permille == 1000U,
         "calibration high endpoint must normalize to full scale");
}

void testInvalidAdcObservationHoldsPriorOutputAndHistory() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 255U, 4095U);
  model = giga_learning::processSignalSample(
              model, validSample(50)).model;

  const std::uint32_t accepted_before =
      model.filter.accepted_sample_count;
  const double estimate_before = model.filter.estimate;
  const auto rejected = giga_learning::processSignalSample(
      model,
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError});

  expect(rejected.status ==
             giga_learning::SignalPipelineStepStatus::InputRejected,
         "named ADC failure must be an ordinary rejected input");
  expect(rejected.output_action ==
             giga_learning::SignalOutputAction::HoldPrevious,
         "ordinary missing input must hold the prior actuator command");
  expect(rejected.model.last_pwm_code == model.last_pwm_code &&
             rejected.model.last_dac_code == model.last_dac_code,
         "rejection must not rewrite output intent");
  expect(rejected.model.filter.accepted_sample_count == accepted_before &&
             near(rejected.model.filter.estimate, estimate_before),
         "rejection must not advance filter time or history");
  expect(rejected.model.rejected_input_count == 1U,
         "rejection must increment its diagnostic counter");
}

void testContradictoryValidatedSampleFaultsSafe() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  const auto model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  const auto step = giga_learning::processSignalSample(
      model, validSample(-1));

  expect(step.status == giga_learning::SignalPipelineStepStatus::Faulted,
         "VALID plus negative raw value must be treated as corruption");
  expect(step.model.fault ==
             giga_learning::SignalPipelineFault::InvalidValidatedSample,
         "contradictory sample must name the violated boundary");
  expect(step.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "internal corruption must request safe outputs");
}

void testUnknownEnumsAndPositiveOutOfRangeSampleFaultSafe() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);

  const auto unknown_sample = giga_learning::processSignalSample(
      model,
      giga_learning::ValidatedAdcSample{
          50, static_cast<giga_learning::AdcSampleStatus>(99)});
  expect(unknown_sample.model.fault ==
             giga_learning::SignalPipelineFault::InvalidValidatedSample &&
             unknown_sample.output_action ==
                 giga_learning::SignalOutputAction::ForceSafeZero,
         "unknown ADC status must not be treated as an ordinary dropout");

  const auto range_sample = giga_learning::processSignalSample(
      model, validSample(4096));
  expect(range_sample.model.fault ==
             giga_learning::SignalPipelineFault::InvalidValidatedSample,
         "VALID sample beyond configured ADC maximum must fault");

  model.state = giga_learning::SignalPipelineState::Fault;
  model.fault = static_cast<giga_learning::SignalPipelineFault>(99);
  const auto unknown_fault = giga_learning::processSignalSample(
      model, validSample(50));
  expect(unknown_fault.model.fault ==
             giga_learning::SignalPipelineFault::InvalidState,
         "unknown latched pipeline fault enum must normalize to InvalidState");
  expect(unknown_fault.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "unknown pipeline fault must retain safe-zero action");
}

void testInternalCorruptionFaultsAndLatchesSafeZero() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  model = giga_learning::processSignalSample(
              model, validSample(80)).model;
  model.pwm_maximum_code = 0U;

  const auto fault = giga_learning::processSignalSample(
      model, validSample(50));
  expect(fault.model.fault ==
             giga_learning::SignalPipelineFault::InvalidPwmMaximum,
         "corrupt PWM maximum must name its fault");
  expect(fault.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "internal fault must force safe outputs");
  expect(fault.model.last_pwm_code == 0U &&
             fault.model.last_dac_code == 0U,
         "faulted logical outputs must become zero");

  const auto latched = giga_learning::processSignalSample(
      fault.model, validSample(100));
  expect(latched.model.fault == fault.model.fault,
         "the first pipeline fault must latch");
  expect(latched.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "faulted pipeline must keep requesting the safe state");
  expect(giga_learning::resetSignalPipeline(fault.model).state ==
             giga_learning::SignalPipelineState::Fault,
         "reset must not hide an internal/configuration fault");
}

void testDormantFilterCorruptionCannotBeResetAway() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  model.filter.initialized = false;
  model.filter.estimate = std::numeric_limits<double>::quiet_NaN();

  const auto reset = giga_learning::resetSignalPipeline(model);
  expect(reset.state == giga_learning::SignalPipelineState::Fault,
         "reset must not overwrite a dormant nonfinite filter estimate");
  expect(reset.fault ==
             giga_learning::SignalPipelineFault::
                 InvalidFilterConfiguration,
         "pipeline must name corrupt filter configuration");
  expect(reset.last_pwm_code == 0U && reset.last_dac_code == 0U,
         "corrupt reset must retain zero output intent");

  const auto step = giga_learning::processSignalSample(
      model, validSample(50));
  expect(step.status == giga_learning::SignalPipelineStepStatus::Faulted &&
             step.output_action ==
                 giga_learning::SignalOutputAction::ForceSafeZero,
         "processing must expose the same dormant filter corruption");

  auto outside_span = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  outside_span.filter.initialized = true;
  outside_span.filter.estimate = 1e100;
  const auto outside_step = giga_learning::processSignalSample(
      outside_span, validSample(50));
  expect(outside_step.model.fault ==
             giga_learning::SignalPipelineFault::
                 InvalidFilterConfiguration,
         "filter estimate outside calibrated span must be corruption");
  expect(outside_step.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "out-of-span stored estimate must not normalize to full scale");
}

void testRelationallyInconsistentOutputAndCountersFault() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto coherent = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  coherent = giga_learning::processSignalSample(
                 coherent, validSample(50)).model;

  auto inconsistent_output = coherent;
  inconsistent_output.last_pwm_code = 1024U;

  const auto rejected_path = giga_learning::processSignalSample(
      inconsistent_output,
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError});
  expect(rejected_path.model.fault ==
             giga_learning::SignalPipelineFault::InvalidState,
         "rejected input must not preserve a contradictory output tuple");
  expect(rejected_path.output_action ==
             giga_learning::SignalOutputAction::ForceSafeZero,
         "contradictory output tuple must force zero");

  auto inconsistent_intent = coherent;
  inconsistent_intent.last_requested_permille = 250U;
  inconsistent_intent.last_pwm_code = 1024U;
  inconsistent_intent.last_dac_code = 1024U;
  const auto intent_fault = giga_learning::processSignalSample(
      inconsistent_intent,
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError});
  expect(intent_fault.model.fault ==
             giga_learning::SignalPipelineFault::InvalidState,
         "stored intent must remain derived from the filter estimate");

  auto inconsistent_counters = giga_learning::makeSignalPipeline(
      calibration, 0.5, 4095U, 4095U, 4095U);
  inconsistent_counters.accepted_input_count = 1U;
  const auto counter_fault = giga_learning::processSignalSample(
      inconsistent_counters, validSample(50));
  expect(counter_fault.model.fault ==
             giga_learning::SignalPipelineFault::InvalidState,
         "pipeline/filter diagnostic relationships are model invariants");
}

void testResetClearsOnlyValidDynamicState() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto model = giga_learning::makeSignalPipeline(
      calibration, 0.3, 4095U, 255U, 4095U);
  model = giga_learning::processSignalSample(
              model, validSample(60)).model;
  model = giga_learning::processSignalSample(
              model,
              giga_learning::ValidatedAdcSample{
                  -1, giga_learning::AdcSampleStatus::ReadError})
              .model;

  const auto reset = giga_learning::resetSignalPipeline(model);
  expect(reset.state == giga_learning::SignalPipelineState::Ready,
         "valid reset must remain ready");
  expect(near(reset.filter.alpha, 0.3) && !reset.filter.initialized,
         "reset must preserve configuration and clear filter history");
  expect(reset.input_attempt_count == 0U &&
             reset.accepted_input_count == 0U &&
             reset.rejected_input_count == 0U,
         "reset must clear pipeline diagnostics");
  expect(reset.last_requested_permille == 0U &&
             reset.last_pwm_code == 0U && reset.last_dac_code == 0U,
         "reset must restore safe output intent");
}

void testNormalizationPolicyAndFailures() {
  const giga_learning::LinearCalibration calibration{0U, 1000U, 0, 1000};

  auto result = giga_learning::normalizeMicrovoltsToPermille(
      calibration, 500.5);
  expect(result.status == giga_learning::NormalizedSignalStatus::Ok &&
             result.permille == 501U,
         "exact half-permille must round upward");

  result = giga_learning::normalizeMicrovoltsToPermille(
      calibration, -1.0);
  expect(result.status ==
             giga_learning::NormalizedSignalStatus::ClampedLow &&
             result.permille == 0U,
         "normalization below the span must clamp visibly");

  result = giga_learning::normalizeMicrovoltsToPermille(
      calibration, 1001.0);
  expect(result.status ==
             giga_learning::NormalizedSignalStatus::ClampedHigh &&
             result.permille == 1000U,
         "normalization above the span must clamp visibly");

  result = giga_learning::normalizeMicrovoltsToPermille(
      calibration, std::numeric_limits<double>::quiet_NaN());
  expect(result.status ==
             giga_learning::NormalizedSignalStatus::NonFiniteInput,
         "nonfinite physical value must be rejected");

  const giga_learning::LinearCalibration invalid{0U, 0U, 0, 1000};
  result = giga_learning::normalizeMicrovoltsToPermille(invalid, 0.0);
  expect(result.status ==
             giga_learning::NormalizedSignalStatus::InvalidCalibration,
         "normalization must independently defend its calibration boundary");
}

void testDiagnosticCountersWrapModulo() {
  const giga_learning::LinearCalibration calibration{0U, 100U, 0, 1000};
  auto accepted_model = giga_learning::makeSignalPipeline(
      calibration, 1.0, 4095U, 4095U, 4095U);
  accepted_model.input_attempt_count =
      std::numeric_limits<std::uint32_t>::max();
  accepted_model.accepted_input_count =
      std::numeric_limits<std::uint32_t>::max();
  accepted_model.filter.accepted_sample_count =
      std::numeric_limits<std::uint32_t>::max();
  accepted_model.filter.initialized = true;
  accepted_model.filter.estimate = 500.0;
  accepted_model.last_requested_permille = 500U;
  accepted_model.last_pwm_code = 2048U;
  accepted_model.last_dac_code = 2048U;
  const auto accepted = giga_learning::processSignalSample(
      accepted_model, validSample(50));
  expect(accepted.model.input_attempt_count == 0U &&
             accepted.model.accepted_input_count == 0U,
         "accepted diagnostics must wrap modulo 2^32");

  auto rejected_model = giga_learning::makeSignalPipeline(
      calibration, 1.0, 4095U, 4095U, 4095U);
  rejected_model.input_attempt_count =
      std::numeric_limits<std::uint32_t>::max();
  rejected_model.rejected_input_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto rejected = giga_learning::processSignalSample(
      rejected_model,
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError});
  expect(rejected.model.rejected_input_count == 0U,
         "rejected diagnostics must wrap modulo 2^32");
}

void testDiagnosticNamesAreStable() {
  expect(giga_learning::signalPipelineFaultName(
             giga_learning::SignalPipelineFault::FilterFailure) ==
             std::string("FILTER_FAILURE"),
         "pipeline fault name must be stable");
  expect(giga_learning::signalOutputActionName(
             giga_learning::SignalOutputAction::HoldPrevious) ==
             std::string("HOLD_PREVIOUS"),
         "output action name must be stable");
  expect(giga_learning::normalizedSignalStatusName(
             giga_learning::NormalizedSignalStatus::ClampedHigh) ==
             std::string("CLAMPED_HIGH"),
         "normalization status name must be stable");
}

}  // namespace

int main() {
  testConstructionValidatesEveryConfigurationBoundary();
  testEndpointsReachBothOutputsFromOneIntent();
  testKnownFilterResponseDrivesRoundedCodes();
  testCalibrationClampRemainsVisible();
  testInvalidAdcObservationHoldsPriorOutputAndHistory();
  testContradictoryValidatedSampleFaultsSafe();
  testUnknownEnumsAndPositiveOutOfRangeSampleFaultSafe();
  testInternalCorruptionFaultsAndLatchesSafeZero();
  testDormantFilterCorruptionCannotBeResetAway();
  testRelationallyInconsistentOutputAndCountersFault();
  testResetClearsOnlyValidDynamicState();
  testNormalizationPolicyAndFailures();
  testDiagnosticCountersWrapModulo();
  testDiagnosticNamesAreStable();
  std::cout << "All calibrated-signal-pipeline tests passed\n";
  return 0;
}

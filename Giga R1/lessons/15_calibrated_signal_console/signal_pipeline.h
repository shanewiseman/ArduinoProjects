#ifndef GIGA_LEARNING_SIGNAL_PIPELINE_H
#define GIGA_LEARNING_SIGNAL_PIPELINE_H

#include <cstdint>

#include "adc_sample.h"
#include "linear_calibration.h"
#include "one_pole_filter.h"
#include "output_mapping.h"

namespace giga_learning {

enum class NormalizedSignalStatus : std::uint8_t {
  Ok,
  ClampedLow,
  ClampedHigh,
  InvalidCalibration,
  NonFiniteInput
};

struct NormalizedSignalResult {
  NormalizedSignalStatus status;
  std::uint32_t permille;
};

// Translate a calibrated physical value into a hardware-independent 0..1000
// output intent. The calibration voltages define the endpoints. Exact
// half-permille results round upward; values outside the span clamp visibly.
NormalizedSignalResult normalizeMicrovoltsToPermille(
    const LinearCalibration& calibration,
    double microvolts);

enum class SignalPipelineState : std::uint8_t {
  Ready,
  Fault
};

enum class SignalPipelineFault : std::uint8_t {
  None,
  InvalidState,
  InvalidCalibration,
  InvalidAdcMaximum,
  CalibrationOutsideAdcRange,
  InvalidFilterConfiguration,
  InvalidPwmMaximum,
  InvalidDacMaximum,
  InvalidValidatedSample,
  FilterFailure,
  NormalizationFailure,
  PwmMappingFailure,
  DacMappingFailure
};

struct SignalPipelineModel {
  SignalPipelineState state;
  SignalPipelineFault fault;
  LinearCalibration calibration;
  OnePoleFilterModel filter;
  std::uint32_t adc_maximum_code;
  std::uint32_t pwm_maximum_code;
  std::uint32_t dac_maximum_code;
  std::uint32_t input_attempt_count;
  std::uint32_t accepted_input_count;
  std::uint32_t rejected_input_count;
  std::uint32_t last_requested_permille;
  std::uint32_t last_pwm_code;
  std::uint32_t last_dac_code;
};

enum class SignalPipelineStepStatus : std::uint8_t {
  Applied,
  InputRejected,
  Faulted
};

enum class SignalOutputAction : std::uint8_t {
  ApplyNew,
  HoldPrevious,
  ForceSafeZero
};

struct SignalPipelineStep {
  SignalPipelineModel model;
  SignalPipelineStepStatus status;
  SignalOutputAction output_action;
  bool has_measurement;
  CalibrationStatus calibration_status;
  NormalizedSignalStatus normalization_status;
  std::int32_t calibrated_microvolts;
  double filtered_microvolts;
  std::uint32_t requested_permille;
  std::uint32_t pwm_code;
  std::uint32_t dac_code;
};

SignalPipelineModel makeSignalPipeline(
    const LinearCalibration& calibration,
    double filter_alpha,
    std::uint32_t adc_maximum_code,
    std::uint32_t pwm_maximum_code,
    std::uint32_t dac_maximum_code);

// Process exactly one already-validated ADC observation. An ordinary invalid
// ADC observation holds the last committed output. An internal/configuration
// fault latches and requests safe zero on both output adapters.
SignalPipelineStep processSignalSample(
    const SignalPipelineModel& current,
    const ValidatedAdcSample& sample);

// A reset clears valid dynamic state and restores output intent to zero. It
// does not erase a latched configuration or internal fault.
SignalPipelineModel resetSignalPipeline(
    const SignalPipelineModel& current);

const char* normalizedSignalStatusName(NormalizedSignalStatus status);
const char* signalPipelineFaultName(SignalPipelineFault fault);
const char* signalPipelineStepStatusName(SignalPipelineStepStatus status);
const char* signalOutputActionName(SignalOutputAction action);

}  // namespace giga_learning

#endif

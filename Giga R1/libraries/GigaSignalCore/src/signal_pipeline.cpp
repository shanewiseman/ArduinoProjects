#include "signal_pipeline.h"

#include <cmath>

namespace giga_learning {
namespace {

bool knownPipelineFault(SignalPipelineFault fault) {
  switch (fault) {
    case SignalPipelineFault::None:
    case SignalPipelineFault::InvalidState:
    case SignalPipelineFault::InvalidCalibration:
    case SignalPipelineFault::InvalidAdcMaximum:
    case SignalPipelineFault::CalibrationOutsideAdcRange:
    case SignalPipelineFault::InvalidFilterConfiguration:
    case SignalPipelineFault::InvalidPwmMaximum:
    case SignalPipelineFault::InvalidDacMaximum:
    case SignalPipelineFault::InvalidValidatedSample:
    case SignalPipelineFault::FilterFailure:
    case SignalPipelineFault::NormalizationFailure:
    case SignalPipelineFault::PwmMappingFailure:
    case SignalPipelineFault::DacMappingFailure:
      return true;
  }
  return false;
}

bool knownAdcSampleStatus(AdcSampleStatus status) {
  switch (status) {
    case AdcSampleStatus::Valid:
    case AdcSampleStatus::ReadError:
    case AdcSampleStatus::OutOfRange:
    case AdcSampleStatus::InvalidResolution:
      return true;
  }
  return false;
}

bool validFilterConfiguration(const OnePoleFilterModel& filter,
                              const LinearCalibration& calibration) {
  if (filter.state != OnePoleFilterState::Ready ||
      filter.fault != OnePoleFilterFault::None ||
      !std::isfinite(filter.alpha) || filter.alpha <= 0.0 ||
      filter.alpha > 1.0 || !std::isfinite(filter.estimate)) {
    return false;
  }
  if (!filter.initialized) {
    return filter.estimate == 0.0 &&
           filter.accepted_sample_count == 0U;
  }

  const double low = static_cast<double>(calibration.low_microvolts);
  const double high = static_cast<double>(calibration.high_microvolts);
  const double span = high - low;
  const double tolerance = (span > 1.0 ? span : 1.0) * 1e-12;
  return filter.estimate >= low - tolerance &&
         filter.estimate <= high + tolerance;
}

SignalPipelineFault inspectModel(const SignalPipelineModel& model) {
  if (model.state == SignalPipelineState::Fault) {
    return !knownPipelineFault(model.fault) ||
                   model.fault == SignalPipelineFault::None
               ? SignalPipelineFault::InvalidState
               : model.fault;
  }
  if (model.state != SignalPipelineState::Ready ||
      model.fault != SignalPipelineFault::None) {
    return SignalPipelineFault::InvalidState;
  }
  if (!validateCalibration(model.calibration).valid) {
    return SignalPipelineFault::InvalidCalibration;
  }
  if (model.adc_maximum_code == 0U) {
    return SignalPipelineFault::InvalidAdcMaximum;
  }
  if (model.calibration.high_code > model.adc_maximum_code) {
    return SignalPipelineFault::CalibrationOutsideAdcRange;
  }
  if (!validFilterConfiguration(model.filter, model.calibration)) {
    return SignalPipelineFault::InvalidFilterConfiguration;
  }
  if (model.pwm_maximum_code == 0U) {
    return SignalPipelineFault::InvalidPwmMaximum;
  }
  if (model.dac_maximum_code == 0U) {
    return SignalPipelineFault::InvalidDacMaximum;
  }
  if (model.last_requested_permille > PERMILLE_FULL_SCALE ||
      model.last_pwm_code > model.pwm_maximum_code ||
      model.last_dac_code > model.dac_maximum_code) {
    return SignalPipelineFault::InvalidState;
  }
  if (!model.filter.initialized && model.last_requested_permille != 0U) {
    return SignalPipelineFault::InvalidState;
  }
  if (model.filter.initialized) {
    const NormalizedSignalResult expected_intent =
        normalizeMicrovoltsToPermille(
            model.calibration, model.filter.estimate);
    if (expected_intent.status ==
            NormalizedSignalStatus::InvalidCalibration ||
        expected_intent.status == NormalizedSignalStatus::NonFiniteInput ||
        expected_intent.permille != model.last_requested_permille) {
      return SignalPipelineFault::InvalidState;
    }
  }
  const OutputMappingResult expected_pwm = mapPermilleToOutputCode(
      model.last_requested_permille, model.pwm_maximum_code);
  const OutputMappingResult expected_dac = mapPermilleToOutputCode(
      model.last_requested_permille, model.dac_maximum_code);
  if (expected_pwm.status != OutputMappingStatus::Ok ||
      expected_dac.status != OutputMappingStatus::Ok ||
      expected_pwm.code != model.last_pwm_code ||
      expected_dac.code != model.last_dac_code) {
    return SignalPipelineFault::InvalidState;
  }
  if (model.input_attempt_count !=
          model.accepted_input_count + model.rejected_input_count ||
      model.accepted_input_count != model.filter.accepted_sample_count ||
      model.filter.rejected_sample_count != 0U) {
    return SignalPipelineFault::InvalidState;
  }
  return SignalPipelineFault::None;
}

SignalPipelineModel latchFault(const SignalPipelineModel& current,
                               SignalPipelineFault fault) {
  SignalPipelineModel next = current;
  next.state = SignalPipelineState::Fault;
  if (current.state != SignalPipelineState::Fault ||
      !knownPipelineFault(current.fault) ||
      current.fault == SignalPipelineFault::None) {
    next.fault = fault;
  }
  next.last_requested_permille = 0U;
  next.last_pwm_code = 0U;
  next.last_dac_code = 0U;
  return next;
}

SignalPipelineStep makeFaultStep(const SignalPipelineModel& current,
                                 SignalPipelineFault fault) {
  const SignalPipelineModel model = latchFault(current, fault);
  return SignalPipelineStep{
      model,
      SignalPipelineStepStatus::Faulted,
      SignalOutputAction::ForceSafeZero,
      false,
      CalibrationStatus::InvalidCalibration,
      NormalizedSignalStatus::InvalidCalibration,
      0,
      0.0,
      0U,
      0U,
      0U};
}

SignalPipelineStep makeRejectedStep(
    const SignalPipelineModel& model) {
  return SignalPipelineStep{
      model,
      SignalPipelineStepStatus::InputRejected,
      SignalOutputAction::HoldPrevious,
      false,
      CalibrationStatus::InvalidCalibration,
      NormalizedSignalStatus::InvalidCalibration,
      0,
      0.0,
      model.last_requested_permille,
      model.last_pwm_code,
      model.last_dac_code};
}

}  // namespace

NormalizedSignalResult normalizeMicrovoltsToPermille(
    const LinearCalibration& calibration,
    double microvolts) {
  if (!validateCalibration(calibration).valid) {
    return NormalizedSignalResult{
        NormalizedSignalStatus::InvalidCalibration, 0U};
  }
  if (!std::isfinite(microvolts)) {
    return NormalizedSignalResult{
        NormalizedSignalStatus::NonFiniteInput, 0U};
  }

  NormalizedSignalStatus status = NormalizedSignalStatus::Ok;
  double bounded_microvolts = microvolts;
  if (microvolts < calibration.low_microvolts) {
    bounded_microvolts = calibration.low_microvolts;
    status = NormalizedSignalStatus::ClampedLow;
  } else if (microvolts > calibration.high_microvolts) {
    bounded_microvolts = calibration.high_microvolts;
    status = NormalizedSignalStatus::ClampedHigh;
  }

  const double voltage_span =
      static_cast<double>(calibration.high_microvolts) -
      calibration.low_microvolts;
  const double offset =
      bounded_microvolts - calibration.low_microvolts;
  const double scaled =
      offset * static_cast<double>(PERMILLE_FULL_SCALE) / voltage_span;
  std::uint32_t permille =
      static_cast<std::uint32_t>(std::floor(scaled + 0.5));
  if (permille > PERMILLE_FULL_SCALE) {
    permille = PERMILLE_FULL_SCALE;
  }
  return NormalizedSignalResult{status, permille};
}

SignalPipelineModel makeSignalPipeline(
    const LinearCalibration& calibration,
    double filter_alpha,
    std::uint32_t adc_maximum_code,
    std::uint32_t pwm_maximum_code,
    std::uint32_t dac_maximum_code) {
  SignalPipelineModel model{
      SignalPipelineState::Ready,
      SignalPipelineFault::None,
      calibration,
      makeOnePoleFilter(filter_alpha),
      adc_maximum_code,
      pwm_maximum_code,
      dac_maximum_code,
      0U,
      0U,
      0U,
      0U,
      0U,
      0U};

  const SignalPipelineFault fault = inspectModel(model);
  if (fault != SignalPipelineFault::None) {
    model = latchFault(model, fault);
  }
  return model;
}

SignalPipelineStep processSignalSample(
    const SignalPipelineModel& current,
    const ValidatedAdcSample& sample) {
  const SignalPipelineFault existing_fault = inspectModel(current);
  if (existing_fault != SignalPipelineFault::None) {
    return makeFaultStep(current, existing_fault);
  }

  SignalPipelineModel next = current;
  ++next.input_attempt_count;

  if (!knownAdcSampleStatus(sample.status)) {
    return makeFaultStep(next, SignalPipelineFault::InvalidValidatedSample);
  }
  if (sample.status == AdcSampleStatus::Valid &&
      (sample.raw_code < 0 ||
       static_cast<std::uint32_t>(sample.raw_code) >
           next.adc_maximum_code)) {
    return makeFaultStep(next, SignalPipelineFault::InvalidValidatedSample);
  }
  if (sample.status != AdcSampleStatus::Valid) {
    ++next.rejected_input_count;
    return makeRejectedStep(next);
  }

  const CalibrationResult calibration = applyCalibration(
      next.calibration, static_cast<std::uint32_t>(sample.raw_code));
  if (calibration.status == CalibrationStatus::InvalidCalibration) {
    return makeFaultStep(next, SignalPipelineFault::InvalidCalibration);
  }

  const OnePoleFilterStep filter_step = updateOnePoleFilter(
      next.filter, static_cast<double>(calibration.microvolts));
  if (filter_step.status != OnePoleFilterStepStatus::Accepted ||
      !filter_step.has_output) {
    next.filter = filter_step.model;
    return makeFaultStep(next, SignalPipelineFault::FilterFailure);
  }
  next.filter = filter_step.model;

  const NormalizedSignalResult normalization =
      normalizeMicrovoltsToPermille(
          next.calibration, filter_step.output);
  if (normalization.status ==
          NormalizedSignalStatus::InvalidCalibration ||
      normalization.status == NormalizedSignalStatus::NonFiniteInput) {
    return makeFaultStep(next, SignalPipelineFault::NormalizationFailure);
  }

  const OutputMappingResult pwm_mapping = mapPermilleToOutputCode(
      normalization.permille, next.pwm_maximum_code);
  if (pwm_mapping.status != OutputMappingStatus::Ok) {
    return makeFaultStep(next, SignalPipelineFault::PwmMappingFailure);
  }
  const OutputMappingResult dac_mapping = mapPermilleToOutputCode(
      normalization.permille, next.dac_maximum_code);
  if (dac_mapping.status != OutputMappingStatus::Ok) {
    return makeFaultStep(next, SignalPipelineFault::DacMappingFailure);
  }

  ++next.accepted_input_count;
  next.last_requested_permille = normalization.permille;
  next.last_pwm_code = pwm_mapping.code;
  next.last_dac_code = dac_mapping.code;

  return SignalPipelineStep{
      next,
      SignalPipelineStepStatus::Applied,
      SignalOutputAction::ApplyNew,
      true,
      calibration.status,
      normalization.status,
      calibration.microvolts,
      filter_step.output,
      normalization.permille,
      pwm_mapping.code,
      dac_mapping.code};
}

SignalPipelineModel resetSignalPipeline(
    const SignalPipelineModel& current) {
  const SignalPipelineFault fault = inspectModel(current);
  if (fault != SignalPipelineFault::None) {
    return latchFault(current, fault);
  }
  return makeSignalPipeline(
      current.calibration,
      current.filter.alpha,
      current.adc_maximum_code,
      current.pwm_maximum_code,
      current.dac_maximum_code);
}

const char* normalizedSignalStatusName(NormalizedSignalStatus status) {
  switch (status) {
    case NormalizedSignalStatus::Ok:
      return "OK";
    case NormalizedSignalStatus::ClampedLow:
      return "CLAMPED_LOW";
    case NormalizedSignalStatus::ClampedHigh:
      return "CLAMPED_HIGH";
    case NormalizedSignalStatus::InvalidCalibration:
      return "INVALID_CALIBRATION";
    case NormalizedSignalStatus::NonFiniteInput:
      return "NONFINITE_INPUT";
  }
  return "UNKNOWN_STATUS";
}

const char* signalPipelineFaultName(SignalPipelineFault fault) {
  switch (fault) {
    case SignalPipelineFault::None:
      return "NONE";
    case SignalPipelineFault::InvalidState:
      return "INVALID_STATE";
    case SignalPipelineFault::InvalidCalibration:
      return "INVALID_CALIBRATION";
    case SignalPipelineFault::InvalidAdcMaximum:
      return "INVALID_ADC_MAXIMUM";
    case SignalPipelineFault::CalibrationOutsideAdcRange:
      return "CALIBRATION_OUTSIDE_ADC_RANGE";
    case SignalPipelineFault::InvalidFilterConfiguration:
      return "INVALID_FILTER_CONFIGURATION";
    case SignalPipelineFault::InvalidPwmMaximum:
      return "INVALID_PWM_MAXIMUM";
    case SignalPipelineFault::InvalidDacMaximum:
      return "INVALID_DAC_MAXIMUM";
    case SignalPipelineFault::InvalidValidatedSample:
      return "INVALID_VALIDATED_SAMPLE";
    case SignalPipelineFault::FilterFailure:
      return "FILTER_FAILURE";
    case SignalPipelineFault::NormalizationFailure:
      return "NORMALIZATION_FAILURE";
    case SignalPipelineFault::PwmMappingFailure:
      return "PWM_MAPPING_FAILURE";
    case SignalPipelineFault::DacMappingFailure:
      return "DAC_MAPPING_FAILURE";
  }
  return "UNKNOWN_FAULT";
}

const char* signalPipelineStepStatusName(SignalPipelineStepStatus status) {
  switch (status) {
    case SignalPipelineStepStatus::Applied:
      return "APPLIED";
    case SignalPipelineStepStatus::InputRejected:
      return "INPUT_REJECTED";
    case SignalPipelineStepStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

const char* signalOutputActionName(SignalOutputAction action) {
  switch (action) {
    case SignalOutputAction::ApplyNew:
      return "APPLY_NEW";
    case SignalOutputAction::HoldPrevious:
      return "HOLD_PREVIOUS";
    case SignalOutputAction::ForceSafeZero:
      return "FORCE_SAFE_ZERO";
  }
  return "UNKNOWN_ACTION";
}

}  // namespace giga_learning

#include "signal_application.h"

#include <limits>

namespace giga_learning {
namespace {

SampleScheduleDecision makeNoScheduleDecision(
    const SampleScheduleModel& model) {
  return SampleScheduleDecision{model, false, 0U, 0U, 0U};
}

SignalPipelineStep makeNoPipelineStep(const SignalPipelineModel& model) {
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

bool isKnownApplicationState(SignalApplicationState state) {
  switch (state) {
    case SignalApplicationState::NotStarted:
    case SignalApplicationState::Running:
    case SignalApplicationState::Fault:
      return true;
  }
  return false;
}

}  // namespace

SignalApplication::SignalApplication(
    ClockPort& clock,
    SignalSensorPort& sensor,
    SignalOutputPort& output,
    const SignalApplicationConfig& config)
    : clock_(clock),
      sensor_(sensor),
      output_(output),
      config_(config),
      state_(SignalApplicationState::NotStarted),
      fault_(SignalApplicationFault::None),
      schedule_{SampleScheduleState::Fault,
                SampleScheduleFault::InvalidState,
                0U,
                0U,
                0U,
                0U},
      pipeline_(makeSignalPipeline(config.calibration,
                                   config.filter_alpha,
                                   config.adc_maximum_code,
                                   config.pwm_maximum_code,
                                   config.dac_maximum_code)),
      diagnostics_{0U, 0U, 0U, 0U, 0U, 0U} {}

void SignalApplication::increment(std::uint32_t& counter) {
  if (counter != std::numeric_limits<std::uint32_t>::max()) {
    ++counter;
  }
}

void SignalApplication::commandZero() {
  output_.commandZero();
  increment(diagnostics_.zero_command_count);
}

void SignalApplication::latchFault(SignalApplicationFault fault) {
  if (state_ == SignalApplicationState::Fault &&
      fault_ != SignalApplicationFault::None) {
    return;
  }
  state_ = SignalApplicationState::Fault;
  fault_ = fault == SignalApplicationFault::None
               ? SignalApplicationFault::InvalidState
               : fault;
}

SignalStartResult SignalApplication::start() {
  if (!isKnownApplicationState(state_)) {
    commandZero();
    latchFault(SignalApplicationFault::InvalidState);
    return SignalStartResult{SignalStartStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::CommandedZero,
                             false,
                             0U};
  }

  if (state_ == SignalApplicationState::Running) {
    return SignalStartResult{SignalStartStatus::AlreadyStarted,
                             state_,
                             fault_,
                             SignalOutputEffect::None,
                             false,
                             0U};
  }
  if (state_ == SignalApplicationState::Fault) {
    return SignalStartResult{SignalStartStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::None,
                             false,
                             0U};
  }

  // This is the first intentional port effect. It occurs even when later
  // configuration validation fails.
  commandZero();

  if (pipeline_.state != SignalPipelineState::Ready ||
      pipeline_.fault != SignalPipelineFault::None) {
    latchFault(SignalApplicationFault::InvalidConfiguration);
    return SignalStartResult{SignalStartStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::CommandedZero,
                             false,
                             0U};
  }

  if (config_.sample_period_us == 0U ||
      config_.sample_period_us > MAX_UNAMBIGUOUS_PERIOD_US) {
    schedule_ = makeSampleSchedule(0U, config_.sample_period_us);
    latchFault(SignalApplicationFault::InvalidSchedule);
    return SignalStartResult{SignalStartStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::CommandedZero,
                             false,
                             0U};
  }

  const std::uint32_t started_at_us = clock_.nowMicros();
  schedule_ = makeSampleSchedule(started_at_us, config_.sample_period_us);
  if (schedule_.state != SampleScheduleState::Waiting ||
      schedule_.fault != SampleScheduleFault::None) {
    latchFault(SignalApplicationFault::InvalidSchedule);
    return SignalStartResult{SignalStartStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::CommandedZero,
                             true,
                             started_at_us};
  }

  state_ = SignalApplicationState::Running;
  fault_ = SignalApplicationFault::None;
  return SignalStartResult{SignalStartStatus::Started,
                           state_,
                           fault_,
                           SignalOutputEffect::CommandedZero,
                           true,
                           started_at_us};
}

SignalServiceResult SignalApplication::makeEmptyServiceResult(
    SignalServiceStatus status) const {
  return SignalServiceResult{status,
                             state_,
                             fault_,
                             SignalOutputEffect::None,
                             false,
                             0U,
                             false,
                             makeNoScheduleDecision(schedule_),
                             false,
                             ValidatedAdcSample{
                                 0, AdcSampleStatus::InvalidResolution},
                             false,
                             makeNoPipelineStep(pipeline_)};
}

SignalServiceResult SignalApplication::serviceOnce() {
  increment(diagnostics_.service_call_count);

  if (!isKnownApplicationState(state_)) {
    commandZero();
    latchFault(SignalApplicationFault::InvalidState);
    SignalServiceResult result =
        makeEmptyServiceResult(SignalServiceStatus::Faulted);
    result.output_effect = SignalOutputEffect::CommandedZero;
    return result;
  }
  if (state_ == SignalApplicationState::NotStarted) {
    return makeEmptyServiceResult(SignalServiceStatus::NotStarted);
  }
  if (state_ == SignalApplicationState::Fault) {
    return makeEmptyServiceResult(SignalServiceStatus::Faulted);
  }
  if (fault_ != SignalApplicationFault::None) {
    commandZero();
    latchFault(SignalApplicationFault::InvalidState);
    SignalServiceResult result =
        makeEmptyServiceResult(SignalServiceStatus::Faulted);
    result.output_effect = SignalOutputEffect::CommandedZero;
    return result;
  }

  const std::uint32_t now_us = clock_.nowMicros();
  const SampleScheduleDecision decision =
      serviceSampleSchedule(schedule_, now_us);
  schedule_ = decision.model;

  SignalServiceResult result =
      makeEmptyServiceResult(SignalServiceStatus::Waiting);
  result.has_time = true;
  result.observed_at_us = now_us;
  result.has_schedule_decision = true;
  result.schedule_decision = decision;

  if (schedule_.state != SampleScheduleState::Waiting ||
      schedule_.fault != SampleScheduleFault::None) {
    commandZero();
    latchFault(SignalApplicationFault::InvalidSchedule);
    result.status = SignalServiceStatus::Faulted;
    result.state = state_;
    result.fault = fault_;
    result.output_effect = SignalOutputEffect::CommandedZero;
    return result;
  }

  if (!decision.sample_due) {
    increment(diagnostics_.waiting_service_count);
    return result;
  }

  const ValidatedAdcSample sample = sensor_.readSample();
  increment(diagnostics_.sensor_read_count);
  const SignalPipelineStep step = processSignalSample(pipeline_, sample);
  pipeline_ = step.model;
  result.has_sample = true;
  result.sample = sample;
  result.has_pipeline_step = true;
  result.pipeline_step = step;

  const bool coherent_apply =
      step.status == SignalPipelineStepStatus::Applied &&
      step.output_action == SignalOutputAction::ApplyNew &&
      step.has_measurement &&
      step.model.state == SignalPipelineState::Ready;
  const bool coherent_hold =
      step.status == SignalPipelineStepStatus::InputRejected &&
      step.output_action == SignalOutputAction::HoldPrevious &&
      !step.has_measurement &&
      step.model.state == SignalPipelineState::Ready;
  const bool coherent_fault =
      step.status == SignalPipelineStepStatus::Faulted &&
      step.output_action == SignalOutputAction::ForceSafeZero &&
      step.model.state == SignalPipelineState::Fault &&
      step.model.fault != SignalPipelineFault::None;

  if (coherent_apply) {
    output_.applyCommand(
        SignalOutputCommand{step.pwm_code, step.dac_code});
    increment(diagnostics_.applied_output_count);
    result.status = SignalServiceStatus::Applied;
    result.output_effect = SignalOutputEffect::AppliedCommand;
    return result;
  }

  if (coherent_hold) {
    increment(diagnostics_.held_output_count);
    result.status = SignalServiceStatus::InputRejected;
    result.output_effect = SignalOutputEffect::HeldPrevious;
    return result;
  }

  commandZero();
  latchFault(coherent_fault ? SignalApplicationFault::PipelineFault
                            : SignalApplicationFault::InvalidState);
  result.status = SignalServiceStatus::Faulted;
  result.state = state_;
  result.fault = fault_;
  result.output_effect = SignalOutputEffect::CommandedZero;
  return result;
}

SignalResetResult SignalApplication::resetSignalPath() {
  if (state_ == SignalApplicationState::Fault) {
    return SignalResetResult{SignalResetStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::None};
  }
  if (state_ != SignalApplicationState::Running ||
      fault_ != SignalApplicationFault::None) {
    return SignalResetResult{SignalResetStatus::RefusedNotRunning,
                             state_,
                             fault_,
                             SignalOutputEffect::None};
  }

  pipeline_ = resetSignalPipeline(pipeline_);
  if (pipeline_.state != SignalPipelineState::Ready ||
      pipeline_.fault != SignalPipelineFault::None) {
    commandZero();
    latchFault(SignalApplicationFault::PipelineFault);
    return SignalResetResult{SignalResetStatus::Faulted,
                             state_,
                             fault_,
                             SignalOutputEffect::CommandedZero};
  }

  commandZero();
  return SignalResetResult{SignalResetStatus::Applied,
                           state_,
                           fault_,
                           SignalOutputEffect::CommandedZero};
}

SignalApplicationState SignalApplication::state() const {
  return state_;
}

SignalApplicationFault SignalApplication::fault() const {
  return fault_;
}

const SampleScheduleModel& SignalApplication::schedule() const {
  return schedule_;
}

const SignalPipelineModel& SignalApplication::pipeline() const {
  return pipeline_;
}

const SignalApplicationDiagnostics& SignalApplication::diagnostics() const {
  return diagnostics_;
}

const char* signalApplicationStateName(SignalApplicationState state) {
  switch (state) {
    case SignalApplicationState::NotStarted:
      return "NOT_STARTED";
    case SignalApplicationState::Running:
      return "RUNNING";
    case SignalApplicationState::Fault:
      return "FAULT";
  }
  return "UNKNOWN_STATE";
}

const char* signalApplicationFaultName(SignalApplicationFault fault) {
  switch (fault) {
    case SignalApplicationFault::None:
      return "NONE";
    case SignalApplicationFault::InvalidConfiguration:
      return "INVALID_CONFIGURATION";
    case SignalApplicationFault::InvalidSchedule:
      return "INVALID_SCHEDULE";
    case SignalApplicationFault::PipelineFault:
      return "PIPELINE_FAULT";
    case SignalApplicationFault::InvalidState:
      return "INVALID_STATE";
  }
  return "UNKNOWN_FAULT";
}

const char* signalOutputEffectName(SignalOutputEffect effect) {
  switch (effect) {
    case SignalOutputEffect::None:
      return "NONE";
    case SignalOutputEffect::AppliedCommand:
      return "APPLIED_COMMAND";
    case SignalOutputEffect::HeldPrevious:
      return "HELD_PREVIOUS";
    case SignalOutputEffect::CommandedZero:
      return "COMMANDED_ZERO";
  }
  return "UNKNOWN_EFFECT";
}

const char* signalStartStatusName(SignalStartStatus status) {
  switch (status) {
    case SignalStartStatus::Started:
      return "STARTED";
    case SignalStartStatus::AlreadyStarted:
      return "ALREADY_STARTED";
    case SignalStartStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

const char* signalServiceStatusName(SignalServiceStatus status) {
  switch (status) {
    case SignalServiceStatus::NotStarted:
      return "NOT_STARTED";
    case SignalServiceStatus::Waiting:
      return "WAITING";
    case SignalServiceStatus::Applied:
      return "APPLIED";
    case SignalServiceStatus::InputRejected:
      return "INPUT_REJECTED";
    case SignalServiceStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

const char* signalResetStatusName(SignalResetStatus status) {
  switch (status) {
    case SignalResetStatus::Applied:
      return "APPLIED";
    case SignalResetStatus::RefusedNotRunning:
      return "REFUSED_NOT_RUNNING";
    case SignalResetStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

}  // namespace giga_learning

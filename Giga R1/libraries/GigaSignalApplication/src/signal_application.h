#ifndef GIGA_SIGNAL_APPLICATION_H
#define GIGA_SIGNAL_APPLICATION_H

#include <cstdint>

#include <GigaSignalCore.h>

#include "signal_ports.h"

namespace giga_learning {

struct SignalApplicationConfig {
  std::uint32_t sample_period_us;
  LinearCalibration calibration;
  double filter_alpha;
  std::uint32_t adc_maximum_code;
  std::uint32_t pwm_maximum_code;
  std::uint32_t dac_maximum_code;
};

enum class SignalApplicationState : std::uint8_t {
  NotStarted,
  Running,
  Fault
};

enum class SignalApplicationFault : std::uint8_t {
  None,
  InvalidConfiguration,
  InvalidSchedule,
  PipelineFault,
  InvalidState
};

enum class SignalOutputEffect : std::uint8_t {
  None,
  AppliedCommand,
  HeldPrevious,
  CommandedZero
};

enum class SignalStartStatus : std::uint8_t {
  Started,
  AlreadyStarted,
  Faulted
};

struct SignalStartResult {
  SignalStartStatus status;
  SignalApplicationState state;
  SignalApplicationFault fault;
  SignalOutputEffect output_effect;
  bool clock_was_read;
  std::uint32_t started_at_us;
};

enum class SignalServiceStatus : std::uint8_t {
  NotStarted,
  Waiting,
  Applied,
  InputRejected,
  Faulted
};

// C++14 has no std::optional. The has_* flags state which snapshots are
// meaningful for a particular service result; placeholder fields must not be
// interpreted when their flag is false.
struct SignalServiceResult {
  SignalServiceStatus status;
  SignalApplicationState state;
  SignalApplicationFault fault;
  SignalOutputEffect output_effect;
  bool has_time;
  std::uint32_t observed_at_us;
  bool has_schedule_decision;
  SampleScheduleDecision schedule_decision;
  bool has_sample;
  ValidatedAdcSample sample;
  bool has_pipeline_step;
  SignalPipelineStep pipeline_step;
};

enum class SignalResetStatus : std::uint8_t {
  Applied,
  RefusedNotRunning,
  Faulted
};

struct SignalResetResult {
  SignalResetStatus status;
  SignalApplicationState state;
  SignalApplicationFault fault;
  SignalOutputEffect output_effect;
};

struct SignalApplicationDiagnostics {
  std::uint32_t service_call_count;
  std::uint32_t waiting_service_count;
  std::uint32_t sensor_read_count;
  std::uint32_t applied_output_count;
  std::uint32_t held_output_count;
  std::uint32_t zero_command_count;
};

class SignalApplication {
 public:
  SignalApplication(ClockPort& clock,
                    SignalSensorPort& sensor,
                    SignalOutputPort& output,
                    const SignalApplicationConfig& config);

  SignalApplication(const SignalApplication&) = delete;
  SignalApplication& operator=(const SignalApplication&) = delete;

  // Construction stores references but performs no I/O. start() is the
  // explicit first effect: command zero, validate, read the clock, and anchor
  // the schedule. A second start is rejected without another port call.
  SignalStartResult start();

  // One call reads the clock once and performs at most one sensor read and at
  // most one output command. It never loops until a deadline arrives.
  SignalServiceResult serviceOnce();

  // Reset dynamic pipeline history and command zero while preserving schedule
  // phase/counters. A faulted or unstarted application refuses reset.
  SignalResetResult resetSignalPath();

  SignalApplicationState state() const;
  SignalApplicationFault fault() const;
  const SampleScheduleModel& schedule() const;
  const SignalPipelineModel& pipeline() const;
  const SignalApplicationDiagnostics& diagnostics() const;

 private:
  void increment(std::uint32_t& counter);
  void commandZero();
  void latchFault(SignalApplicationFault fault);
  SignalServiceResult makeEmptyServiceResult(
      SignalServiceStatus status) const;

  ClockPort& clock_;
  SignalSensorPort& sensor_;
  SignalOutputPort& output_;
  const SignalApplicationConfig config_;
  SignalApplicationState state_;
  SignalApplicationFault fault_;
  SampleScheduleModel schedule_;
  SignalPipelineModel pipeline_;
  SignalApplicationDiagnostics diagnostics_;
};

const char* signalApplicationStateName(SignalApplicationState state);
const char* signalApplicationFaultName(SignalApplicationFault fault);
const char* signalOutputEffectName(SignalOutputEffect effect);
const char* signalStartStatusName(SignalStartStatus status);
const char* signalServiceStatusName(SignalServiceStatus status);
const char* signalResetStatusName(SignalResetStatus status);

}  // namespace giga_learning

#endif

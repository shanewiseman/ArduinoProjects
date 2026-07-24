#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <string>

#include <GigaSignalApplication.h>

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

enum class PortEvent : std::uint8_t {
  ClockRead,
  SensorRead,
  OutputApply,
  OutputZero
};

struct EventLog {
  PortEvent events[32];
  std::uint32_t count;

  void add(PortEvent event) {
    expect(count < 32U, "test event log must not overflow");
    events[count++] = event;
  }

  void clear() {
    count = 0U;
  }
};

class FakeClock : public giga_learning::ClockPort {
 public:
  explicit FakeClock(EventLog& log)
      : log_(log), now_us(0U), call_count(0U) {}

  std::uint32_t nowMicros() override {
    log_.add(PortEvent::ClockRead);
    ++call_count;
    return now_us;
  }

  EventLog& log_;
  std::uint32_t now_us;
  std::uint32_t call_count;
};

class FakeSensor : public giga_learning::SignalSensorPort {
 public:
  explicit FakeSensor(EventLog& log)
      : log_(log),
        next_sample{0, giga_learning::AdcSampleStatus::Valid},
        call_count(0U) {}

  giga_learning::ValidatedAdcSample readSample() override {
    log_.add(PortEvent::SensorRead);
    ++call_count;
    return next_sample;
  }

  EventLog& log_;
  giga_learning::ValidatedAdcSample next_sample;
  std::uint32_t call_count;
};

class FakeOutput : public giga_learning::SignalOutputPort {
 public:
  explicit FakeOutput(EventLog& log)
      : log_(log),
        apply_count(0U),
        zero_count(0U),
        last_command{0U, 0U} {}

  void applyCommand(
      const giga_learning::SignalOutputCommand& command) override {
    log_.add(PortEvent::OutputApply);
    ++apply_count;
    last_command = command;
  }

  void commandZero() override {
    log_.add(PortEvent::OutputZero);
    ++zero_count;
    last_command = giga_learning::SignalOutputCommand{0U, 0U};
  }

  EventLog& log_;
  std::uint32_t apply_count;
  std::uint32_t zero_count;
  giga_learning::SignalOutputCommand last_command;
};

giga_learning::SignalApplicationConfig validConfig() {
  return giga_learning::SignalApplicationConfig{
      100U,
      giga_learning::LinearCalibration{0U, 100U, 0, 1000},
      1.0,
      4095U,
      255U,
      4095U};
}

void testConstructionIsPureAndStartOrderIsVisible() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;

  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  expect(log.count == 0U,
         "construction must store dependencies without performing I/O");
  expect(app.state() ==
             giga_learning::SignalApplicationState::NotStarted,
         "a constructed application must expose NOT_STARTED");

  const auto start = app.start();
  expect(start.status == giga_learning::SignalStartStatus::Started,
         "valid start must enter RUNNING");
  expect(start.clock_was_read && start.started_at_us == 1000U,
         "start must expose the clock value that anchored the schedule");
  expect(log.count == 2U &&
             log.events[0] == PortEvent::OutputZero &&
             log.events[1] == PortEvent::ClockRead,
         "start must command zero before it anchors time");
  expect(app.schedule().next_due_us == 1100U,
         "first deadline must be one period after the injected time");

  const auto repeated = app.start();
  expect(repeated.status ==
             giga_learning::SignalStartStatus::AlreadyStarted,
         "a repeated start must be rejected explicitly");
  expect(log.count == 2U,
         "a repeated start must cause no additional port effects");
}

void testWaitingAndDueCallGraph() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  app.start();
  log.clear();

  clock.now_us = 1099U;
  const auto waiting = app.serviceOnce();
  expect(waiting.status == giga_learning::SignalServiceStatus::Waiting,
         "early service must return WAITING");
  expect(waiting.has_time && waiting.has_schedule_decision &&
             !waiting.has_sample && !waiting.has_pipeline_step,
         "waiting result flags must prevent placeholder interpretation");
  expect(log.count == 1U && log.events[0] == PortEvent::ClockRead,
         "waiting service must read only the clock");

  log.clear();
  clock.now_us = 1100U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          50, giga_learning::AdcSampleStatus::Valid};
  const auto applied = app.serviceOnce();
  expect(applied.status == giga_learning::SignalServiceStatus::Applied,
         "due valid input must be applied");
  expect(applied.has_sample && applied.has_pipeline_step,
         "due result must expose both input and policy snapshots");
  expect(log.count == 3U &&
             log.events[0] == PortEvent::ClockRead &&
             log.events[1] == PortEvent::SensorRead &&
             log.events[2] == PortEvent::OutputApply,
         "due service order must be clock, sensor, then output");
  expect(output.last_command.pwm_code == 128U &&
             output.last_command.dac_code == 2048U,
         "one half-scale intent must use each configured output maximum");
  expect(app.diagnostics().service_call_count == 2U &&
             app.diagnostics().waiting_service_count == 1U &&
             app.diagnostics().sensor_read_count == 1U &&
             app.diagnostics().applied_output_count == 1U,
         "application diagnostics must match real port decisions");
}

void testRejectedObservationHoldsWithoutOutputCall() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  app.start();

  clock.now_us = 1100U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          25, giga_learning::AdcSampleStatus::Valid};
  app.serviceOnce();
  const std::uint32_t prior_pwm = output.last_command.pwm_code;
  const std::uint32_t prior_dac = output.last_command.dac_code;
  const std::uint32_t prior_filter_count =
      app.pipeline().filter.accepted_sample_count;

  log.clear();
  clock.now_us = 1200U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError};
  const auto rejected = app.serviceOnce();
  expect(rejected.status ==
             giga_learning::SignalServiceStatus::InputRejected &&
             rejected.output_effect ==
                 giga_learning::SignalOutputEffect::HeldPrevious,
         "ordinary sensor error must produce an explicit hold decision");
  expect(log.count == 2U &&
             log.events[0] == PortEvent::ClockRead &&
             log.events[1] == PortEvent::SensorRead,
         "hold means no physical output-port function is called");
  expect(output.last_command.pwm_code == prior_pwm &&
             output.last_command.dac_code == prior_dac,
         "held output state must remain unchanged");
  expect(app.pipeline().filter.accepted_sample_count == prior_filter_count,
         "rejected input must not advance filter history");
  expect(app.diagnostics().held_output_count == 1U,
         "hold decisions must be observable in diagnostics");
}

void testLateServiceStillReadsOnce() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  app.start();
  log.clear();

  clock.now_us = 1505U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          100, giga_learning::AdcSampleStatus::Valid};
  const auto late = app.serviceOnce();
  expect(late.schedule_decision.scheduled_at_us == 1500U &&
             late.schedule_decision.missed_slot_count == 4U &&
             late.schedule_decision.lateness_us == 5U,
         "application must preserve the core newest-due-slot evidence");
  expect(sensor.call_count == 1U && output.apply_count == 1U,
         "overload must never fabricate catch-up reads or writes");
}

void testInvalidConfigurationFaultsBeforeClockRead() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  auto config = validConfig();
  config.filter_alpha = 0.0;
  giga_learning::SignalApplication bad_core(
      clock, sensor, output, config);

  const auto core_start = bad_core.start();
  expect(core_start.status == giga_learning::SignalStartStatus::Faulted &&
             core_start.fault ==
                 giga_learning::SignalApplicationFault::
                     InvalidConfiguration,
         "invalid core configuration must fault at start");
  expect(log.count == 1U && log.events[0] == PortEvent::OutputZero &&
             clock.call_count == 0U,
         "invalid configuration must command zero without reading time");

  EventLog period_log{{}, 0U};
  FakeClock period_clock(period_log);
  FakeSensor period_sensor(period_log);
  FakeOutput period_output(period_log);
  auto period_config = validConfig();
  period_config.sample_period_us = 0U;
  giga_learning::SignalApplication bad_period(
      period_clock, period_sensor, period_output, period_config);
  const auto period_start = bad_period.start();
  expect(period_start.fault ==
             giga_learning::SignalApplicationFault::InvalidSchedule &&
             bad_period.schedule().fault ==
                 giga_learning::SampleScheduleFault::InvalidPeriod,
         "invalid period must retain the underlying schedule reason");
  expect(period_clock.call_count == 0U && period_output.zero_count == 1U,
         "known-invalid period must fail without a meaningless clock read");
}

void testPipelineFaultCommandsZeroOnceAndLatches() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  app.start();
  log.clear();

  clock.now_us = 1100U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::Valid};
  const auto fault = app.serviceOnce();
  expect(fault.status == giga_learning::SignalServiceStatus::Faulted &&
             fault.fault ==
                 giga_learning::SignalApplicationFault::PipelineFault,
         "contradictory trusted input must fault the application");
  expect(app.pipeline().fault ==
             giga_learning::SignalPipelineFault::InvalidValidatedSample,
         "application fault must retain the precise pipeline reason");
  expect(log.count == 3U &&
             log.events[0] == PortEvent::ClockRead &&
             log.events[1] == PortEvent::SensorRead &&
             log.events[2] == PortEvent::OutputZero,
         "runtime policy fault must end in one zero command");

  log.clear();
  clock.now_us = 1200U;
  const auto latched = app.serviceOnce();
  expect(latched.status == giga_learning::SignalServiceStatus::Faulted &&
             log.count == 0U,
         "latched fault service must perform no repeated port calls");
  const auto reset = app.resetSignalPath();
  expect(reset.status == giga_learning::SignalResetStatus::Faulted &&
             log.count == 0U,
         "reset must not erase a latched internal fault");
}

void testResetClearsPipelineButPreservesSchedule() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  clock.now_us = 1000U;
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());
  app.start();
  clock.now_us = 1100U;
  sensor.next_sample =
      giga_learning::ValidatedAdcSample{
          75, giga_learning::AdcSampleStatus::Valid};
  app.serviceOnce();
  const std::uint32_t next_due_before = app.schedule().next_due_us;
  const std::uint32_t schedule_count_before = app.schedule().sample_count;

  log.clear();
  const auto reset = app.resetSignalPath();
  expect(reset.status == giga_learning::SignalResetStatus::Applied &&
             log.count == 1U &&
             log.events[0] == PortEvent::OutputZero,
         "valid reset must issue exactly one zero command");
  expect(!app.pipeline().filter.initialized &&
             app.pipeline().accepted_input_count == 0U,
         "reset must clear pipeline/filter dynamic history");
  expect(app.schedule().next_due_us == next_due_before &&
             app.schedule().sample_count == schedule_count_before,
         "reset must preserve schedule phase and schedule diagnostics");
}

void testServiceBeforeStartHasNoEffectsAndNamesAreStable() {
  EventLog log{{}, 0U};
  FakeClock clock(log);
  FakeSensor sensor(log);
  FakeOutput output(log);
  giga_learning::SignalApplication app(
      clock, sensor, output, validConfig());

  const auto result = app.serviceOnce();
  expect(result.status ==
             giga_learning::SignalServiceStatus::NotStarted &&
             log.count == 0U,
         "service before start must be visible and effect free");
  expect(std::string(giga_learning::signalApplicationStateName(
                         giga_learning::SignalApplicationState::Running)) ==
             "RUNNING" &&
             std::string(giga_learning::signalOutputEffectName(
                         giga_learning::SignalOutputEffect::HeldPrevious)) ==
                 "HELD_PREVIOUS" &&
             std::string(giga_learning::signalServiceStatusName(
                         giga_learning::SignalServiceStatus::Faulted)) ==
                 "FAULTED",
         "diagnostic names are part of the observable contract");
}

}  // namespace

int main() {
  testConstructionIsPureAndStartOrderIsVisible();
  testWaitingAndDueCallGraph();
  testRejectedObservationHoldsWithoutOutputCall();
  testLateServiceStillReadsOnce();
  testInvalidConfigurationFaultsBeforeClockRead();
  testPipelineFaultCommandsZeroOnceAndLatches();
  testResetClearsPipelineButPreservesSchedule();
  testServiceBeforeStartHasNoEffectsAndNamesAreStable();
  std::cout << "signal application tests passed\n";
  return 0;
}

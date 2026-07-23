// Lesson 17: run the production SignalApplication against deterministic
// clock, sensor, and output fakes. No GPIO, ADC, PWM, or DAC calls occur.

#include <Arduino.h>

#include <GigaSignalApplication.h>

constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000U;

class ManualClock : public giga_learning::ClockPort {
 public:
  std::uint32_t now_us = 0U;
  std::uint32_t read_count = 0U;

  std::uint32_t nowMicros() override {
    ++read_count;
    return now_us;
  }
};

class ScriptedSensor : public giga_learning::SignalSensorPort {
 public:
  giga_learning::ValidatedAdcSample next_sample{
      0, giga_learning::AdcSampleStatus::Valid};
  std::uint32_t read_count = 0U;

  giga_learning::ValidatedAdcSample readSample() override {
    ++read_count;
    return next_sample;
  }
};

class RecordingOutput : public giga_learning::SignalOutputPort {
 public:
  std::uint32_t apply_count = 0U;
  std::uint32_t zero_count = 0U;
  giga_learning::SignalOutputCommand last_command{0U, 0U};

  void applyCommand(
      const giga_learning::SignalOutputCommand& command) override {
    ++apply_count;
    last_command = command;
  }

  void commandZero() override {
    ++zero_count;
    last_command = giga_learning::SignalOutputCommand{0U, 0U};
  }
};

ManualClock fake_clock;
ScriptedSensor fake_sensor;
RecordingOutput fake_output;

constexpr giga_learning::SignalApplicationConfig APP_CONFIG{
    100U,
    giga_learning::LinearCalibration{0U, 100U, 0, 1000},
    1.0,
    4095U,
    255U,
    4095U};

giga_learning::SignalApplication application(
    fake_clock, fake_sensor, fake_output, APP_CONFIG);

void printService(const char* scenario,
                  const giga_learning::SignalServiceResult& result) {
  Serial.print("TRACE scenario=");
  Serial.print(scenario);
  Serial.print(" status=");
  Serial.print(giga_learning::signalServiceStatusName(result.status));
  Serial.print(" state=");
  Serial.print(giga_learning::signalApplicationStateName(result.state));
  Serial.print(" fault=");
  Serial.print(giga_learning::signalApplicationFaultName(result.fault));
  Serial.print(" effect=");
  Serial.print(giga_learning::signalOutputEffectName(result.output_effect));
  Serial.print(" has_time=");
  Serial.print(result.has_time ? 1 : 0);
  Serial.print(" now_us=");
  if (result.has_time) {
    Serial.print(result.observed_at_us);
  } else {
    Serial.print("NA");
  }
  Serial.print(" sample_due=");
  Serial.print(result.has_schedule_decision &&
                       result.schedule_decision.sample_due
                   ? 1
                   : 0);
  Serial.print(" missed_slots=");
  if (result.has_schedule_decision) {
    Serial.print(result.schedule_decision.missed_slot_count);
  } else {
    Serial.print("NA");
  }
  Serial.print(" raw=");
  if (result.has_sample) {
    Serial.print(result.sample.raw_code);
  } else {
    Serial.print("NA");
  }
  Serial.print(" pwm_recorded=");
  Serial.print(fake_output.last_command.pwm_code);
  Serial.print(" dac_recorded=");
  Serial.println(fake_output.last_command.dac_code);
}

void printTotals() {
  const giga_learning::SignalApplicationDiagnostics& diagnostics =
      application.diagnostics();
  Serial.print("TOTAL clock_reads=");
  Serial.print(fake_clock.read_count);
  Serial.print(" sensor_reads=");
  Serial.print(fake_sensor.read_count);
  Serial.print(" output_applies=");
  Serial.print(fake_output.apply_count);
  Serial.print(" output_zeros=");
  Serial.print(fake_output.zero_count);
  Serial.print(" services=");
  Serial.print(diagnostics.service_call_count);
  Serial.print(" waits=");
  Serial.print(diagnostics.waiting_service_count);
  Serial.print(" holds=");
  Serial.print(diagnostics.held_output_count);
  Serial.print(" missed_total=");
  Serial.println(application.schedule().total_missed_slot_count);
}

void runDeterministicScenario() {
  const giga_learning::SignalServiceResult before_start =
      application.serviceOnce();
  printService("before_start", before_start);

  fake_clock.now_us = 1000U;
  const giga_learning::SignalStartResult start = application.start();
  Serial.print("START status=");
  Serial.print(giga_learning::signalStartStatusName(start.status));
  Serial.print(" started_at_us=");
  Serial.print(start.started_at_us);
  Serial.print(" effect=");
  Serial.println(giga_learning::signalOutputEffectName(start.output_effect));

  fake_clock.now_us = 1099U;
  printService("early", application.serviceOnce());

  fake_clock.now_us = 1100U;
  fake_sensor.next_sample = giga_learning::ValidatedAdcSample{
      25, giga_learning::AdcSampleStatus::Valid};
  printService("first_valid", application.serviceOnce());

  fake_clock.now_us = 1200U;
  fake_sensor.next_sample = giga_learning::ValidatedAdcSample{
      -1, giga_learning::AdcSampleStatus::ReadError};
  printService("ordinary_read_error", application.serviceOnce());

  fake_clock.now_us = 1505U;
  fake_sensor.next_sample = giga_learning::ValidatedAdcSample{
      100, giga_learning::AdcSampleStatus::Valid};
  printService("late_valid", application.serviceOnce());

  const giga_learning::SignalResetResult reset =
      application.resetSignalPath();
  Serial.print("RESET status=");
  Serial.print(giga_learning::signalResetStatusName(reset.status));
  Serial.print(" effect=");
  Serial.print(giga_learning::signalOutputEffectName(reset.output_effect));
  Serial.print(" next_due_us=");
  Serial.println(application.schedule().next_due_us);
  printTotals();
}

void setup() {
  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // One bounded startup wait.
  }

  Serial.println("READY lesson=17 FAKE_DRIVEN_APPLICATION");
  Serial.println(
      "NO_HARDWARE_PORTS clock=MANUAL sensor=SCRIPTED output=RECORDING");
  runDeterministicScenario();
  Serial.println("DONE deterministic_scenario=1 loop_has_no_work=1");
}

void loop() {
  // The complete deterministic scenario ran once. There is intentionally no
  // live hardware work to hide behind the fakes.
}

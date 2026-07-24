// Lesson 18: bind the host-tested application to real GIGA adapters. Arduino
// calls live only in this composition root; the application and core
// libraries remain hardware independent.

#include <Arduino.h>

#include <limits.h>

#include <GigaSignalApplication.h>

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr pin_size_t PWM_OUTPUT_PIN = D3;
constexpr pin_size_t DAC_OUTPUT_PIN = DAC_0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr int OUTPUT_RESOLUTION_BITS = 12;
constexpr std::uint32_t ADC_MAXIMUM_CODE = 4095U;
constexpr std::uint32_t OUTPUT_MAXIMUM_CODE = 4095U;
constexpr std::uint32_t SAMPLE_PERIOD_US = 20000U;
constexpr double FILTER_ALPHA = 0.2;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000U;

static_assert(DAC_0 == A12, "this lesson requires the DAC0/A12 alias");
static_assert(OUTPUT_MAXIMUM_CODE <=
                  static_cast<std::uint32_t>(INT_MAX),
              "analogWrite() accepts an int output code");

enum class CalibrationProvenance : std::uint8_t {
  NominalPlaceholder,
  Measured
};

// Replace these values and the provenance only after completing Lesson 11's
// physical measurement and held-out validation workflow.
constexpr CalibrationProvenance CALIBRATION_PROVENANCE =
    CalibrationProvenance::NominalPlaceholder;
constexpr giga_learning::LinearCalibration ACTIVE_CALIBRATION{
    0U, 4095U, 0, 3300000};

class ArduinoMicrosClock : public giga_learning::ClockPort {
 public:
  std::uint32_t nowMicros() override {
    return static_cast<std::uint32_t>(micros());
  }
};

class A0SensorAdapter : public giga_learning::SignalSensorPort {
 public:
  void begin() {
    analogReadResolution(ADC_RESOLUTION_BITS);
    warmup_ = readHardware();
  }

  giga_learning::ValidatedAdcSample warmup() const {
    return warmup_;
  }

  void injectOrdinaryErrorOnce() {
    inject_error_once_ = true;
  }

  void injectContradictionOnce() {
    inject_contradiction_once_ = true;
  }

  giga_learning::ValidatedAdcSample readSample() override {
    if (inject_contradiction_once_) {
      inject_contradiction_once_ = false;
      return giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::Valid};
    }
    if (inject_error_once_) {
      inject_error_once_ = false;
      return giga_learning::ValidatedAdcSample{
          -1, giga_learning::AdcSampleStatus::ReadError};
    }
    return readHardware();
  }

 private:
  giga_learning::ValidatedAdcSample readHardware() {
    return giga_learning::validateAdcSample(
        analogRead(ADC_INPUT_PIN), ADC_RESOLUTION_BITS);
  }

  bool inject_error_once_ = false;
  bool inject_contradiction_once_ = false;
  giga_learning::ValidatedAdcSample warmup_{
      0, giga_learning::AdcSampleStatus::InvalidResolution};
};

class DualAnalogOutputAdapter : public giga_learning::SignalOutputPort {
 public:
  void begin() {
    // Establish D3 LOW before the PWM peripheral claims it, then explicitly
    // command both output codes zero before USB startup can wait.
    digitalWrite(PWM_OUTPUT_PIN, LOW);
    pinMode(PWM_OUTPUT_PIN, OUTPUT);
    digitalWrite(PWM_OUTPUT_PIN, LOW);
    analogWriteResolution(OUTPUT_RESOLUTION_BITS);
    commandZero();
  }

  void applyCommand(
      const giga_learning::SignalOutputCommand& command) override {
    // Sequential void API calls: commanded together by policy, but neither
    // simultaneous nor acknowledged by hardware.
    analogWrite(PWM_OUTPUT_PIN, static_cast<int>(command.pwm_code));
    analogWrite(DAC_OUTPUT_PIN, static_cast<int>(command.dac_code));
  }

  void commandZero() override {
    analogWrite(PWM_OUTPUT_PIN, 0);
    analogWrite(DAC_OUTPUT_PIN, 0);
  }
};

ArduinoMicrosClock application_clock;
A0SensorAdapter sensor_adapter;
DualAnalogOutputAdapter output_adapter;

constexpr giga_learning::SignalApplicationConfig APP_CONFIG{
    SAMPLE_PERIOD_US,
    ACTIVE_CALIBRATION,
    FILTER_ALPHA,
    ADC_MAXIMUM_CODE,
    OUTPUT_MAXIMUM_CODE,
    OUTPUT_MAXIMUM_CODE};

giga_learning::SignalApplication application(
    application_clock, sensor_adapter, output_adapter, APP_CONFIG);

std::uint32_t report_every_nth_success = 1U;
std::uint32_t rejected_command_count = 0U;
bool application_fault_reported = false;

void incrementSaturating(std::uint32_t& value) {
  if (value != UINT32_MAX) {
    ++value;
  }
}

const char* calibrationProvenanceName() {
  return CALIBRATION_PROVENANCE == CalibrationProvenance::Measured
             ? "MEASURED"
             : "NOMINAL_PLACEHOLDER";
}

void printHelp() {
  Serial.println("COMMANDS one_byte_each");
  Serial.println("  v -> report every accepted sample");
  Serial.println("  q -> report every tenth accepted sample");
  Serial.println("  s -> application/adapters status");
  Serial.println("  r -> reset valid signal history; schedule continues");
  Serial.println("  e -> inject one ordinary sensor READ_ERROR (hold)");
  Serial.println("  f -> inject one contradictory sample (latched fault)");
  Serial.println("  ? -> help");
  Serial.println("  CR/LF -> ignored");
}

void printStatus() {
  const giga_learning::SignalApplicationDiagnostics& diagnostics =
      application.diagnostics();
  Serial.print("STATUS app_state=");
  Serial.print(giga_learning::signalApplicationStateName(
      application.state()));
  Serial.print(" app_fault=");
  Serial.print(giga_learning::signalApplicationFaultName(
      application.fault()));
  Serial.print(" pipeline_fault=");
  Serial.print(giga_learning::signalPipelineFaultName(
      application.pipeline().fault));
  Serial.print(" schedule_fault=");
  Serial.print(giga_learning::sampleScheduleFaultName(
      application.schedule().fault));
  Serial.print(" services=");
  Serial.print(diagnostics.service_call_count);
  Serial.print(" waits=");
  Serial.print(diagnostics.waiting_service_count);
  Serial.print(" reads=");
  Serial.print(diagnostics.sensor_read_count);
  Serial.print(" applies=");
  Serial.print(diagnostics.applied_output_count);
  Serial.print(" holds=");
  Serial.print(diagnostics.held_output_count);
  Serial.print(" zero_commands=");
  Serial.print(diagnostics.zero_command_count);
  Serial.print(" samples=");
  Serial.print(application.schedule().sample_count);
  Serial.print(" missed_slots=");
  Serial.print(application.schedule().total_missed_slot_count);
  Serial.print(" report_every=");
  Serial.print(report_every_nth_success);
  Serial.print(" rejected_commands=");
  Serial.println(rejected_command_count);
}

void printStart(const giga_learning::SignalStartResult& start) {
  Serial.print("START status=");
  Serial.print(giga_learning::signalStartStatusName(start.status));
  Serial.print(" state=");
  Serial.print(giga_learning::signalApplicationStateName(start.state));
  Serial.print(" fault=");
  Serial.print(giga_learning::signalApplicationFaultName(start.fault));
  Serial.print(" effect=");
  Serial.print(giga_learning::signalOutputEffectName(start.output_effect));
  Serial.print(" clock_read=");
  Serial.print(start.clock_was_read ? 1 : 0);
  Serial.print(" started_at_us=");
  Serial.println(start.clock_was_read ? start.started_at_us : 0U);
}

void printSample(const giga_learning::SignalServiceResult& result,
                 std::uint32_t orchestration_duration_us) {
  const giga_learning::SignalPipelineStep& step = result.pipeline_step;
  Serial.print("APP,");
  Serial.print(result.schedule_decision.model.sample_count);
  Serial.print(',');
  Serial.print(result.schedule_decision.scheduled_at_us);
  Serial.print(',');
  Serial.print(result.observed_at_us);
  Serial.print(',');
  Serial.print(orchestration_duration_us);
  Serial.print(',');
  Serial.print(result.schedule_decision.lateness_us);
  Serial.print(',');
  Serial.print(result.schedule_decision.missed_slot_count);
  Serial.print(',');
  Serial.print(result.sample.raw_code);
  Serial.print(',');
  Serial.print(giga_learning::adcSampleStatusName(result.sample.status));
  Serial.print(',');
  if (step.has_measurement) {
    Serial.print(step.calibrated_microvolts);
    Serial.print(',');
    Serial.print(step.filtered_microvolts, 1);
    Serial.print(',');
    Serial.print(step.requested_permille);
    Serial.print(',');
    Serial.print(step.pwm_code);
    Serial.print(',');
    Serial.print(step.dac_code);
  } else {
    Serial.print("NA,NA,");
    Serial.print(step.requested_permille);
    Serial.print(',');
    Serial.print(step.pwm_code);
    Serial.print(',');
    Serial.print(step.dac_code);
  }
  Serial.print(',');
  Serial.print(giga_learning::signalServiceStatusName(result.status));
  Serial.print(',');
  Serial.print(giga_learning::signalApplicationFaultName(result.fault));
  Serial.print(',');
  Serial.print(giga_learning::signalPipelineFaultName(step.model.fault));
  Serial.print(',');
  Serial.print(giga_learning::signalOutputEffectName(result.output_effect));
  Serial.print(',');
  Serial.println(calibrationProvenanceName());
}

void printApplicationFaultOnce() {
  if (application_fault_reported ||
      application.state() != giga_learning::SignalApplicationState::Fault) {
    return;
  }
  application_fault_reported = true;
  Serial.print("APPLICATION_FAULT reason=");
  Serial.print(giga_learning::signalApplicationFaultName(
      application.fault()));
  Serial.print(" pipeline_reason=");
  Serial.print(giga_learning::signalPipelineFaultName(
      application.pipeline().fault));
  Serial.println(" outputs_commanded_zero=1 restart_required=1");
}

void serviceOneCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 'v':
      report_every_nth_success = 1U;
      Serial.println("REPORT every_nth_success=1");
      return;
    case 'q':
      report_every_nth_success = 10U;
      Serial.println("REPORT every_nth_success=10");
      return;
    case 's':
      printStatus();
      return;
    case 'r': {
      const giga_learning::SignalResetResult reset =
          application.resetSignalPath();
      Serial.print("RESET status=");
      Serial.print(giga_learning::signalResetStatusName(reset.status));
      Serial.print(" effect=");
      Serial.println(giga_learning::signalOutputEffectName(
          reset.output_effect));
      return;
    }
    case 'e':
      sensor_adapter.injectOrdinaryErrorOnce();
      Serial.println("INJECT next_sensor_read=ORDINARY_READ_ERROR");
      return;
    case 'f':
      sensor_adapter.injectContradictionOnce();
      Serial.println("INJECT next_sensor_read=CONTRADICTORY_VALID_MINUS_ONE");
      return;
    case '?':
      printHelp();
      return;
    case '\r':
    case '\n':
      return;
    default:
      incrementSaturating(rejected_command_count);
      Serial.print("REJECTED command_ascii=");
      Serial.println(static_cast<unsigned int>(
          static_cast<unsigned char>(command)));
      return;
  }
}

void setup() {
  output_adapter.begin();
  sensor_adapter.begin();

  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // One bounded startup wait.
  }

  Serial.println("READY lesson=18 LAYERED_SIGNAL_FIRMWARE");
  const giga_learning::ValidatedAdcSample warmup = sensor_adapter.warmup();
  Serial.print("WARMUP raw_api_result=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  Serial.print("CONFIG core=GigaSignalCore application=");
  Serial.print("GigaSignalApplication period_us=");
  Serial.print(SAMPLE_PERIOD_US);
  Serial.print(" calibration_provenance=");
  Serial.println(calibrationProvenanceName());
  printStart(application.start());
  Serial.println(
      "APP,sequence,scheduled_us,observed_us,orchestration_duration_us,"
      "lateness_us,missed_slots,raw_api_result,adc_status,calibrated_uv,"
      "filtered_uv,permille,pwm_code,dac_code,service_status,app_fault,"
      "pipeline_fault,output_effect,calibration_provenance");
  printHelp();
  printApplicationFaultOnce();
}

void loop() {
  serviceOneCommand();

  const std::uint32_t service_started_us =
      static_cast<std::uint32_t>(micros());
  const giga_learning::SignalServiceResult result =
      application.serviceOnce();
  const std::uint32_t service_duration_us =
      static_cast<std::uint32_t>(micros()) - service_started_us;

  if (result.has_pipeline_step) {
    const bool applied =
        result.status == giga_learning::SignalServiceStatus::Applied;
    const bool selected =
        applied &&
        (result.pipeline_step.model.accepted_input_count %
             report_every_nth_success ==
         0U);
    if (!applied || selected) {
      printSample(result, service_duration_us);
    }
  }
  printApplicationFaultOnce();
}

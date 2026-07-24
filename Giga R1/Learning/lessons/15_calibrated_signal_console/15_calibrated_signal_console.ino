// Lesson 15: compose the understood Stage 2 policies into one periodic signal
// path. Keep A0, D3, and DAC0/A12 electrically separate; share only GND.

#include <Arduino.h>

#include <limits.h>

#include "adc_sample.h"
#include "sample_schedule.h"
#include "signal_pipeline.h"

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr pin_size_t PWM_OUTPUT_PIN = D3;
constexpr pin_size_t DAC_OUTPUT_PIN = DAC_0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr int OUTPUT_RESOLUTION_BITS = 12;
constexpr std::uint32_t ADC_MAXIMUM_CODE =
    (UINT32_C(1) << ADC_RESOLUTION_BITS) - UINT32_C(1);
constexpr std::uint32_t OUTPUT_MAXIMUM_CODE =
    (UINT32_C(1) << OUTPUT_RESOLUTION_BITS) - UINT32_C(1);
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

// Replace all four points with the Lesson 11 fit and change the provenance
// only after recording that evidence. The checked-in values are not measured.
constexpr CalibrationProvenance CALIBRATION_PROVENANCE =
    CalibrationProvenance::NominalPlaceholder;
constexpr giga_learning::LinearCalibration ACTIVE_CALIBRATION{
    0U, 4095U, 0, 3300000};

giga_learning::SampleScheduleModel sample_schedule{
    giga_learning::SampleScheduleState::Fault,
    giga_learning::SampleScheduleFault::InvalidPeriod,
    0U,
    0U,
    0U,
    0U};

giga_learning::SignalPipelineModel signal_pipeline =
    giga_learning::makeSignalPipeline(
        ACTIVE_CALIBRATION,
        FILTER_ALPHA,
        ADC_MAXIMUM_CODE,
        OUTPUT_MAXIMUM_CODE,
        OUTPUT_MAXIMUM_CODE);

std::uint32_t report_every_nth_sample = 1U;
std::uint32_t suppressed_row_count = 0U;
std::uint32_t rejected_command_count = 0U;
std::uint32_t window_started_at_ms = 0U;
std::uint32_t window_attempt_count = 0U;
std::uint32_t window_success_count = 0U;
std::uint32_t window_printed_success_count = 0U;
std::uint32_t window_forced_row_count = 0U;
std::uint32_t window_suppressed_success_count = 0U;
std::uint32_t window_missed_slot_count = 0U;
std::uint32_t window_max_lateness_us = 0U;
std::uint32_t window_max_service_duration_us = 0U;
bool schedule_fault_reported = false;
bool schedule_fault_output_override = false;
bool pipeline_fault_reported = false;

void incrementSaturating(std::uint32_t& counter) {
  if (counter != UINT32_MAX) {
    ++counter;
  }
}

void addSaturating(std::uint32_t& counter, std::uint32_t amount) {
  if (amount > UINT32_MAX - counter) {
    counter = UINT32_MAX;
  } else {
    counter += amount;
  }
}

const char* calibrationProvenanceName() {
  return CALIBRATION_PROVENANCE == CalibrationProvenance::Measured
             ? "MEASURED"
             : "NOMINAL_PLACEHOLDER";
}

// -------------------------- Hardware adapters -------------------------

giga_learning::ValidatedAdcSample readValidatedSample() {
  return giga_learning::validateAdcSample(
      analogRead(ADC_INPUT_PIN), ADC_RESOLUTION_BITS);
}

void commandBothOutputsZero() {
  analogWrite(PWM_OUTPUT_PIN, 0);
  analogWrite(DAC_OUTPUT_PIN, 0);
}

void configureOutputsAtZero() {
  // D3 begins as an explicit LOW GPIO before the PWM adapter claims it. Both
  // adapters then receive code zero before USB startup work. "Zero code" is a
  // defined lab fallback, not a universal application safety claim.
  digitalWrite(PWM_OUTPUT_PIN, LOW);
  pinMode(PWM_OUTPUT_PIN, OUTPUT);
  digitalWrite(PWM_OUTPUT_PIN, LOW);

  // analogWriteResolution() is process-global. This sketch owns it, sets it
  // once, and deliberately gives both output adapters the same code width.
  analogWriteResolution(OUTPUT_RESOLUTION_BITS);
  commandBothOutputsZero();
}

void commitOutputAction(const giga_learning::SignalPipelineStep& step) {
  switch (step.output_action) {
    case giga_learning::SignalOutputAction::ApplyNew:
      analogWrite(PWM_OUTPUT_PIN, static_cast<int>(step.pwm_code));
      analogWrite(DAC_OUTPUT_PIN, static_cast<int>(step.dac_code));
      return;
    case giga_learning::SignalOutputAction::HoldPrevious:
      // No hardware write: preserve the last committed actuator intent.
      return;
    case giga_learning::SignalOutputAction::ForceSafeZero:
      commandBothOutputsZero();
      return;
  }
}

// ------------------------- Diagnostics adapter ------------------------

void printHelp() {
  Serial.println("COMMANDS one_byte_each");
  Serial.println("  v -> verbose: report every successful sample");
  Serial.println("  q -> reduced observer: report every 10th success");
  Serial.println("  s -> status (sampling continues)");
  Serial.println("  r -> reset valid filter/pipeline state and outputs to zero");
  Serial.println("  w -> reset only the observer-comparison window");
  Serial.println("  ? -> help");
  Serial.println("  CR/LF -> ignored");
}

void printConfiguration() {
  const giga_learning::CalibrationValidation validation =
      giga_learning::validateCalibration(ACTIVE_CALIBRATION);
  Serial.print("CONFIG adc_pin=A0 pwm_pin=D3 dac_pin=DAC0/A12 adc_bits=");
  Serial.print(ADC_RESOLUTION_BITS);
  Serial.print(" output_bits=");
  Serial.print(OUTPUT_RESOLUTION_BITS);
  Serial.print(" period_us=");
  Serial.print(SAMPLE_PERIOD_US);
  Serial.print(" alpha=");
  Serial.print(FILTER_ALPHA, 3);
  Serial.print(" calibration_provenance=");
  Serial.print(calibrationProvenanceName());
  Serial.print(" calibration_structurally_valid=");
  Serial.print(validation.valid ? 1 : 0);
  Serial.print(" calibration_fault=");
  Serial.print(giga_learning::calibrationFaultName(validation.fault));
  Serial.print(" pipeline_state=");
  Serial.print(signal_pipeline.state ==
                       giga_learning::SignalPipelineState::Ready
                   ? "READY"
                   : "FAULT");
  Serial.print(" pipeline_fault=");
  Serial.println(giga_learning::signalPipelineFaultName(
      signal_pipeline.fault));

  Serial.print("CALIBRATION low_code=");
  Serial.print(ACTIVE_CALIBRATION.low_code);
  Serial.print(" high_code=");
  Serial.print(ACTIVE_CALIBRATION.high_code);
  Serial.print(" low_uv=");
  Serial.print(ACTIVE_CALIBRATION.low_microvolts);
  Serial.print(" high_uv=");
  Serial.println(ACTIVE_CALIBRATION.high_microvolts);
}

void printStatus() {
  Serial.print("STATUS schedule_samples=");
  Serial.print(sample_schedule.sample_count);
  Serial.print(" total_missed_slots=");
  Serial.print(sample_schedule.total_missed_slot_count);
  Serial.print(" schedule_fault=");
  Serial.print(giga_learning::sampleScheduleFaultName(
      sample_schedule.fault));
  Serial.print(" schedule_fault_output_override=");
  Serial.print(schedule_fault_output_override ? 1 : 0);
  Serial.print(" pipeline_state=");
  Serial.print(signal_pipeline.state ==
                       giga_learning::SignalPipelineState::Ready
                   ? "READY"
                   : "FAULT");
  Serial.print(" pipeline_fault=");
  Serial.print(giga_learning::signalPipelineFaultName(
      signal_pipeline.fault));
  Serial.print(" attempts=");
  Serial.print(signal_pipeline.input_attempt_count);
  Serial.print(" accepted=");
  Serial.print(signal_pipeline.accepted_input_count);
  Serial.print(" rejected=");
  Serial.print(signal_pipeline.rejected_input_count);
  Serial.print(" filter_accepted=");
  Serial.print(signal_pipeline.filter.accepted_sample_count);
  Serial.print(" report_every=");
  Serial.print(report_every_nth_sample);
  Serial.print(" suppressed_rows=");
  Serial.print(suppressed_row_count);
  Serial.print(" window_elapsed_ms=");
  Serial.print(static_cast<std::uint32_t>(millis() - window_started_at_ms));
  Serial.print(" window_attempts=");
  Serial.print(window_attempt_count);
  Serial.print(" window_successes=");
  Serial.print(window_success_count);
  Serial.print(" window_printed_successes=");
  Serial.print(window_printed_success_count);
  Serial.print(" window_forced_rows=");
  Serial.print(window_forced_row_count);
  Serial.print(" window_suppressed_successes=");
  Serial.print(window_suppressed_success_count);
  Serial.print(" window_missed_slots=");
  Serial.print(window_missed_slot_count);
  Serial.print(" window_max_lateness_us=");
  Serial.print(window_max_lateness_us);
  Serial.print(" window_max_service_duration_us=");
  Serial.print(window_max_service_duration_us);
  Serial.print(" rejected_commands=");
  Serial.print(rejected_command_count);
  Serial.print(" last_permille=");
  Serial.print(signal_pipeline.last_requested_permille);
  Serial.print(" last_pwm_code=");
  Serial.print(signal_pipeline.last_pwm_code);
  Serial.print(" last_dac_code=");
  Serial.println(signal_pipeline.last_dac_code);
}

void printSampleRow(
    const giga_learning::SampleScheduleDecision& decision,
    std::uint32_t service_start_us,
    std::uint32_t service_finished_us,
    const giga_learning::ValidatedAdcSample& sample,
    const giga_learning::SignalPipelineStep& step) {
  Serial.print("SAMPLE,");
  Serial.print(decision.model.sample_count);
  Serial.print(',');
  Serial.print(decision.scheduled_at_us);
  Serial.print(',');
  Serial.print(service_start_us);
  Serial.print(',');
  Serial.print(service_finished_us - service_start_us);
  Serial.print(',');
  Serial.print(decision.lateness_us);
  Serial.print(',');
  Serial.print(decision.missed_slot_count);
  Serial.print(',');
  Serial.print(decision.model.total_missed_slot_count);
  Serial.print(',');
  Serial.print(sample.raw_code);
  Serial.print(',');
  if (sample.status == giga_learning::AdcSampleStatus::Valid) {
    Serial.print(sample.raw_code);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  Serial.print(giga_learning::adcSampleStatusName(sample.status));
  Serial.print(',');

  if (step.has_measurement) {
    Serial.print(step.calibrated_microvolts);
    Serial.print(',');
    Serial.print(giga_learning::calibrationStatusName(
        step.calibration_status));
    Serial.print(',');
    Serial.print(step.filtered_microvolts, 1);
    Serial.print(',');
    Serial.print(step.requested_permille);
    Serial.print(',');
    Serial.print(step.pwm_code);
    Serial.print(',');
    Serial.print(step.dac_code);
    Serial.print(',');
    Serial.print(giga_learning::normalizedSignalStatusName(
        step.normalization_status));
  } else {
    Serial.print("NA,NOT_APPLIED,NA,");
    Serial.print(step.requested_permille);
    Serial.print(',');
    Serial.print(step.pwm_code);
    Serial.print(',');
    Serial.print(step.dac_code);
    Serial.print(",NOT_APPLIED");
  }
  Serial.print(',');
  Serial.print(giga_learning::signalPipelineStepStatusName(step.status));
  Serial.print(',');
  Serial.print(giga_learning::signalPipelineFaultName(step.model.fault));
  Serial.print(',');
  Serial.print(giga_learning::signalOutputActionName(step.output_action));
  Serial.print(',');
  Serial.println(calibrationProvenanceName());
}

void handleScheduleFaultOnce() {
  if (schedule_fault_reported ||
      sample_schedule.state != giga_learning::SampleScheduleState::Fault) {
    return;
  }
  schedule_fault_reported = true;
  schedule_fault_output_override = true;
  commandBothOutputsZero();
  Serial.print("SCHEDULE_FAULT reason=");
  Serial.print(giga_learning::sampleScheduleFaultName(
      sample_schedule.fault));
  Serial.println(" outputs_commanded_zero=1 restart_required=1");
}

void reportPipelineFaultOnce() {
  if (pipeline_fault_reported ||
      signal_pipeline.state != giga_learning::SignalPipelineState::Fault) {
    return;
  }
  pipeline_fault_reported = true;
  Serial.print("PIPELINE_FAULT reason=");
  Serial.print(giga_learning::signalPipelineFaultName(
      signal_pipeline.fault));
  Serial.println(" outputs_commanded_zero=1 reset_refused=1");
}

// -------------------------- Command adapter ---------------------------

void resetValidPipeline() {
  const giga_learning::SignalPipelineModel reset =
      giga_learning::resetSignalPipeline(signal_pipeline);
  signal_pipeline = reset;
  commandBothOutputsZero();

  if (signal_pipeline.state == giga_learning::SignalPipelineState::Ready) {
    Serial.println("RESET applied=1 outputs_code=0 filter_initialized=0");
  } else {
    Serial.print("RESET applied=0 outputs_code=0 reason=");
    Serial.println(giga_learning::signalPipelineFaultName(
        signal_pipeline.fault));
  }
}

void resetObserverWindow() {
  window_started_at_ms = static_cast<std::uint32_t>(millis());
  window_attempt_count = 0U;
  window_success_count = 0U;
  window_printed_success_count = 0U;
  window_forced_row_count = 0U;
  window_suppressed_success_count = 0U;
  window_missed_slot_count = 0U;
  window_max_lateness_us = 0U;
  window_max_service_duration_us = 0U;
  Serial.println("WINDOW_RESET schedule_and_pipeline_unchanged=1");
}

void serviceOneCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 'v':
      report_every_nth_sample = 1U;
      Serial.println("REPORT_MODE every_nth_success=1");
      return;
    case 'q':
      report_every_nth_sample = 10U;
      Serial.println("REPORT_MODE every_nth_success=10");
      return;
    case 's':
      printStatus();
      return;
    case 'r':
      resetValidPipeline();
      return;
    case 'w':
      resetObserverWindow();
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
  configureOutputsAtZero();

  // analogReadResolution() is a separate process-global ADC setting. First
  // use is deliberately warmed before the periodic schedule begins.
  analogReadResolution(ADC_RESOLUTION_BITS);
  const giga_learning::ValidatedAdcSample warmup = readValidatedSample();

  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // This is the lesson's one bounded startup wait.
  }

  Serial.println("READY lesson=15 CALIBRATED_SIGNAL_CONSOLE");
  Serial.print("WARMUP raw_code=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  printConfiguration();
  printHelp();
  Serial.println(
      "SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,"
      "lateness_us,missed_slots,total_missed_slots,raw_api_result,raw_code,"
      "adc_status,calibrated_uv,calibration_status,filtered_uv,permille,"
      "pwm_code,dac_code,normalization_status,pipeline_status,pipeline_fault,"
      "output_action,calibration_provenance");

  sample_schedule = giga_learning::makeSampleSchedule(
      static_cast<std::uint32_t>(micros()), SAMPLE_PERIOD_US);
  window_started_at_ms = static_cast<std::uint32_t>(millis());
  handleScheduleFaultOnce();
  reportPipelineFaultOnce();
}

void loop() {
  const std::uint32_t service_start_us =
      static_cast<std::uint32_t>(micros());
  const giga_learning::SampleScheduleDecision decision =
      giga_learning::serviceSampleSchedule(
          sample_schedule, service_start_us);
  sample_schedule = decision.model;

  if (decision.sample_due) {
    const giga_learning::ValidatedAdcSample sample = readValidatedSample();
    const giga_learning::SignalPipelineStep step =
        giga_learning::processSignalSample(signal_pipeline, sample);
    signal_pipeline = step.model;
    commitOutputAction(step);
    const std::uint32_t service_finished_us =
        static_cast<std::uint32_t>(micros());
    const std::uint32_t service_duration_us =
        service_finished_us - service_start_us;

    incrementSaturating(window_attempt_count);
    addSaturating(window_missed_slot_count, decision.missed_slot_count);
    if (decision.lateness_us > window_max_lateness_us) {
      window_max_lateness_us = decision.lateness_us;
    }
    if (service_duration_us > window_max_service_duration_us) {
      window_max_service_duration_us = service_duration_us;
    }

    const bool ordinary_success =
        step.status == giga_learning::SignalPipelineStepStatus::Applied;
    if (ordinary_success) {
      incrementSaturating(window_success_count);
    }
    const bool selected_success =
        ordinary_success &&
        (step.model.accepted_input_count % report_every_nth_sample == 0U);
    if (!ordinary_success || selected_success) {
      if (ordinary_success) {
        incrementSaturating(window_printed_success_count);
      } else {
        incrementSaturating(window_forced_row_count);
      }
      printSampleRow(
          decision, service_start_us, service_finished_us, sample, step);
    } else {
      incrementSaturating(suppressed_row_count);
      incrementSaturating(window_suppressed_success_count);
    }
  }

  handleScheduleFaultOnce();
  reportPipelineFaultOnce();
  serviceOneCommand();
}

// Lesson 12: calibrate each scheduled ADC result, then update one stateful
// one-pole filter. Wiring: 3V3/GND across pot; wiper -> 1 kOhm -> A0.

#include <Arduino.h>

#include "adc_sample.h"
#include "linear_calibration.h"
#include "one_pole_filter.h"
#include "sample_schedule.h"

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr std::uint32_t ADC_MAXIMUM_CODE = 4095;
constexpr std::uint32_t SAMPLE_PERIOD_US = 20000;
constexpr double ALPHA = 0.2;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000;

// Replace all four values with Lesson 11 evidence before changing this flag.
// The checked-in endpoints are a nominal model, not measured calibration.
constexpr bool CALIBRATION_IS_MEASURED = false;
constexpr giga_learning::LinearCalibration ACTIVE_CALIBRATION{
    0, ADC_MAXIMUM_CODE, 0, 3300000};

giga_learning::SampleScheduleModel sample_schedule{
    giga_learning::SampleScheduleState::Fault,
    giga_learning::SampleScheduleFault::InvalidPeriod,
    0,
    0,
    0,
    0};

giga_learning::OnePoleFilterModel filter_model =
    giga_learning::makeOnePoleFilter(ALPHA);

std::uint32_t invalid_adc_sample_count = 0;
std::uint32_t invalid_calibration_sample_count = 0;
std::uint32_t clamped_low_count = 0;
std::uint32_t clamped_high_count = 0;
std::uint32_t filter_reset_count = 0;
std::uint32_t rejected_command_count = 0;
bool schedule_fault_reported = false;

struct PipelineObservation {
  giga_learning::ValidatedAdcSample adc;
  bool calibration_attempted;
  giga_learning::CalibrationResult calibration;
  bool filter_attempted;
  giga_learning::OnePoleFilterStepStatus filter_status;
  bool has_filtered_output;
  double filtered_microvolts;
  giga_learning::OnePoleFilterFault filter_fault;
};

// ----------------------- Measurement pipeline ------------------------

giga_learning::ValidatedAdcSample readValidatedSample() {
  return giga_learning::validateAdcSample(
      analogRead(ADC_INPUT_PIN), ADC_RESOLUTION_BITS);
}

PipelineObservation acquireCalibrateAndFilter() {
  const giga_learning::ValidatedAdcSample adc = readValidatedSample();
  PipelineObservation observation{
      adc,
      false,
      {giga_learning::CalibrationStatus::InvalidCalibration, 0, 0},
      false,
      giga_learning::OnePoleFilterStepStatus::Faulted,
      false,
      0.0,
      filter_model.fault};

  if (adc.status != giga_learning::AdcSampleStatus::Valid) {
    ++invalid_adc_sample_count;
    return observation;
  }

  observation.calibration_attempted = true;
  observation.calibration = giga_learning::applyCalibration(
      ACTIVE_CALIBRATION, static_cast<std::uint32_t>(adc.raw_code));

  if (observation.calibration.status ==
      giga_learning::CalibrationStatus::InvalidCalibration) {
    ++invalid_calibration_sample_count;
    return observation;
  }

  if (observation.calibration.status ==
      giga_learning::CalibrationStatus::ClampedLow) {
    ++clamped_low_count;
  } else if (observation.calibration.status ==
             giga_learning::CalibrationStatus::ClampedHigh) {
    ++clamped_high_count;
  }

  observation.filter_attempted = true;
  const giga_learning::OnePoleFilterStep filter_step =
      giga_learning::updateOnePoleFilter(
          filter_model,
          static_cast<double>(observation.calibration.microvolts));
  filter_model = filter_step.model;
  observation.filter_status = filter_step.status;
  observation.filter_fault = filter_model.fault;

  if (filter_step.status ==
          giga_learning::OnePoleFilterStepStatus::Accepted &&
      filter_step.has_output) {
    observation.has_filtered_output = true;
    observation.filtered_microvolts = filter_step.output;
  }

  return observation;
}

// ------------------------ Diagnostics adapter -------------------------

const char* calibrationProvenance() {
  return CALIBRATION_IS_MEASURED ? "MEASURED_CONFIG" : "NOMINAL_CONFIG";
}

const char* filterStateName(giga_learning::OnePoleFilterState state) {
  switch (state) {
    case giga_learning::OnePoleFilterState::Ready:
      return "READY";
    case giga_learning::OnePoleFilterState::Fault:
      return "FAULT";
  }
  return "UNKNOWN_STATE";
}

void printHelp() {
  Serial.println("COMMANDS s=status r=reset_filter ?=help CR/LF=ignored");
}

void printConfiguration() {
  const giga_learning::CalibrationValidation calibration_validation =
      giga_learning::validateCalibration(ACTIVE_CALIBRATION);

  Serial.print("CONFIG adc_bits=");
  Serial.print(ADC_RESOLUTION_BITS);
  Serial.print(" period_us=");
  Serial.print(SAMPLE_PERIOD_US);
  Serial.print(" alpha=");
  Serial.print(ALPHA, 6);
  Serial.print(" provenance=");
  Serial.print(calibrationProvenance());
  Serial.print(" low_code=");
  Serial.print(ACTIVE_CALIBRATION.low_code);
  Serial.print(" high_code=");
  Serial.print(ACTIVE_CALIBRATION.high_code);
  Serial.print(" low_uv=");
  Serial.print(ACTIVE_CALIBRATION.low_microvolts);
  Serial.print(" high_uv=");
  Serial.print(ACTIVE_CALIBRATION.high_microvolts);
  Serial.print(" calibration_valid=");
  Serial.print(calibration_validation.valid ? 1 : 0);
  Serial.print(" calibration_fault=");
  Serial.println(giga_learning::calibrationFaultName(
      calibration_validation.fault));
}

void printStatus() {
  Serial.print("STATUS samples=");
  Serial.print(sample_schedule.sample_count);
  Serial.print(" total_missed_slots=");
  Serial.print(sample_schedule.total_missed_slot_count);
  Serial.print(" next_due_us=");
  Serial.print(sample_schedule.next_due_us);
  Serial.print(" schedule_fault=");
  Serial.print(giga_learning::sampleScheduleFaultName(
      sample_schedule.fault));
  Serial.print(" invalid_adc_samples=");
  Serial.print(invalid_adc_sample_count);
  Serial.print(" invalid_calibration_samples=");
  Serial.print(invalid_calibration_sample_count);
  Serial.print(" clamped_low=");
  Serial.print(clamped_low_count);
  Serial.print(" clamped_high=");
  Serial.print(clamped_high_count);
  Serial.print(" filter_state=");
  Serial.print(filterStateName(filter_model.state));
  Serial.print(" filter_fault=");
  Serial.print(giga_learning::onePoleFilterFaultName(filter_model.fault));
  Serial.print(" filter_initialized=");
  Serial.print(filter_model.initialized ? 1 : 0);
  Serial.print(" filter_estimate_uv=");
  if (filter_model.initialized) {
    Serial.print(filter_model.estimate, 3);
  } else {
    Serial.print("NA");
  }
  Serial.print(" filter_accepted=");
  Serial.print(filter_model.accepted_sample_count);
  Serial.print(" filter_rejected=");
  Serial.print(filter_model.rejected_sample_count);
  Serial.print(" filter_resets=");
  Serial.print(filter_reset_count);
  Serial.print(" rejected_commands=");
  Serial.println(rejected_command_count);
}

void printSampleRow(
    const giga_learning::SampleScheduleDecision& decision,
    std::uint32_t service_start_us,
    std::uint32_t service_finished_us,
    const PipelineObservation& observation) {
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
  Serial.print(observation.adc.raw_code);
  Serial.print(',');
  if (observation.adc.status == giga_learning::AdcSampleStatus::Valid) {
    Serial.print(observation.adc.raw_code);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  Serial.print(giga_learning::adcSampleStatusName(observation.adc.status));
  Serial.print(',');

  if (observation.calibration_attempted &&
      observation.calibration.status !=
          giga_learning::CalibrationStatus::InvalidCalibration) {
    Serial.print(observation.calibration.microvolts);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  if (observation.calibration_attempted) {
    Serial.print(giga_learning::calibrationStatusName(
        observation.calibration.status));
  } else {
    Serial.print("NOT_APPLIED");
  }
  Serial.print(',');

  if (observation.has_filtered_output) {
    Serial.print(observation.filtered_microvolts, 3);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  if (observation.filter_attempted) {
    Serial.print(giga_learning::onePoleFilterStepStatusName(
        observation.filter_status));
  } else {
    Serial.print("NOT_APPLIED");
  }
  Serial.print(',');
  Serial.print(giga_learning::onePoleFilterFaultName(
      observation.filter_fault));
  Serial.print(',');
  Serial.println(calibrationProvenance());
}

void reportScheduleFault() {
  if (schedule_fault_reported ||
      sample_schedule.state != giga_learning::SampleScheduleState::Fault) {
    return;
  }
  schedule_fault_reported = true;
  Serial.print("SCHEDULE_FAULT reason=");
  Serial.println(giga_learning::sampleScheduleFaultName(
      sample_schedule.fault));
}

// -------------------------- Command adapter ---------------------------

void resetFilterHistory() {
  const bool configuration_is_valid =
      giga_learning::makeOnePoleFilter(filter_model.alpha).state ==
      giga_learning::OnePoleFilterState::Ready;
  const bool reset_is_allowed =
      filter_model.state == giga_learning::OnePoleFilterState::Ready &&
      filter_model.fault == giga_learning::OnePoleFilterFault::None &&
      configuration_is_valid;

  if (!reset_is_allowed) {
    Serial.print("FILTER_RESET status=REFUSED fault=");
    Serial.println(giga_learning::onePoleFilterFaultName(
        filter_model.fault));
    return;
  }

  filter_model = giga_learning::resetOnePoleFilter(filter_model);
  ++filter_reset_count;
  Serial.print("FILTER_RESET status=APPLIED alpha=");
  Serial.println(filter_model.alpha, 6);
}

void serviceOneCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 's':
    case 'S':
      printStatus();
      return;
    case 'r':
    case 'R':
      resetFilterHistory();
      return;
    case '?':
      printHelp();
      return;
    case '\r':
    case '\n':
      return;
    default:
      ++rejected_command_count;
      Serial.print("REJECTED command_ascii=");
      Serial.println(static_cast<unsigned int>(
          static_cast<unsigned char>(command)));
      return;
  }
}

// ---------------------- Application orchestration ---------------------

void setup() {
  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // Bounded startup wait only.
  }

  analogReadResolution(ADC_RESOLUTION_BITS);
  const giga_learning::ValidatedAdcSample warmup = readValidatedSample();

  Serial.println("READY lesson=12 STATEFUL_FILTERING");
  Serial.print("WARMUP raw_code=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  printConfiguration();
  Serial.print("FILTER_CONFIG state=");
  Serial.print(filterStateName(filter_model.state));
  Serial.print(" fault=");
  Serial.println(giga_learning::onePoleFilterFaultName(filter_model.fault));
  printHelp();
  Serial.println(
      "SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,"
      "lateness_us,missed_slots,total_missed_slots,raw_api_result,raw_code,"
      "adc_status,calibrated_uv,calibration_status,filtered_uv,"
      "filter_step_status,filter_fault,provenance");

  // The ADC warm-up and setup diagnostics precede schedule construction.
  // Remaining USB cost can still make a later service point late.
  sample_schedule = giga_learning::makeSampleSchedule(
      static_cast<std::uint32_t>(micros()), SAMPLE_PERIOD_US);
  reportScheduleFault();
}

void loop() {
  const std::uint32_t service_start_us =
      static_cast<std::uint32_t>(micros());
  const giga_learning::SampleScheduleDecision decision =
      giga_learning::serviceSampleSchedule(
          sample_schedule, service_start_us);
  sample_schedule = decision.model;

  if (decision.sample_due) {
    // Exactly one real acquisition can produce exactly one filter update.
    // Missed slots remain schedule evidence; no synthetic values are created.
    const PipelineObservation observation = acquireCalibrateAndFilter();
    const std::uint32_t service_finished_us =
        static_cast<std::uint32_t>(micros());

    // Required acquisition/calibration/filter work is complete before Serial.
    printSampleRow(
        decision, service_start_us, service_finished_us, observation);
  }

  reportScheduleFault();
  serviceOneCommand();
}

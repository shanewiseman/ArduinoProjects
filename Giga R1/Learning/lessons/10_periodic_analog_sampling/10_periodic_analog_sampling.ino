// Lesson 10: periodically service one real ADC acquisition or count skipped
// slots. Wiring: 3V3/GND across 10 kOhm pot; wiper -> 1 kOhm -> A0.

#include <Arduino.h>

#include "adc_sample.h"
#include "sample_schedule.h"

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr std::uint32_t SAMPLE_PERIOD_US = 20000;
constexpr std::uint32_t INJECTED_STALL_MS = 0;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000;

giga_learning::SampleScheduleModel sample_schedule{
    giga_learning::SampleScheduleState::Fault,
    giga_learning::SampleScheduleFault::InvalidPeriod,
    0,
    0,
    0,
    0};

std::uint32_t invalid_adc_sample_count = 0;
std::uint32_t rejected_command_count = 0;
bool schedule_fault_reported = false;

// --------------------------- Input adapter ----------------------------

giga_learning::ValidatedAdcSample readValidatedSample() {
  const int raw_code = analogRead(ADC_INPUT_PIN);
  return giga_learning::validateAdcSample(raw_code, ADC_RESOLUTION_BITS);
}

// ------------------------ Diagnostics adapter -------------------------

void printHelp() {
  Serial.println("COMMANDS s=status x=named_stall ?=help CR/LF=ignored");
}

void printStatus() {
  Serial.print("STATUS samples=");
  Serial.print(sample_schedule.sample_count);
  Serial.print(" total_missed_slots=");
  Serial.print(sample_schedule.total_missed_slot_count);
  Serial.print(" next_due_us=");
  Serial.print(sample_schedule.next_due_us);
  Serial.print(" invalid_adc_samples=");
  Serial.print(invalid_adc_sample_count);
  Serial.print(" rejected_commands=");
  Serial.print(rejected_command_count);
  Serial.print(" schedule_fault=");
  Serial.println(giga_learning::sampleScheduleFaultName(
      sample_schedule.fault));
}

void printSampleRow(
    const giga_learning::SampleScheduleDecision& decision,
    std::uint32_t service_start_us,
    std::uint32_t service_finished_us,
    const giga_learning::ValidatedAdcSample& sample) {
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
  if (sample.status == giga_learning::AdcSampleStatus::Valid) {
    Serial.print(sample.raw_code);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  Serial.println(giga_learning::adcSampleStatusName(sample.status));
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
    case 'x':
    case 'X':
      if (INJECTED_STALL_MS == 0) {
        Serial.println("STALL_DISABLED set_INJECTED_STALL_MS_then_rebuild");
      } else {
        Serial.print("STALL_BEGIN duration_ms=");
        Serial.println(INJECTED_STALL_MS);
        delay(INJECTED_STALL_MS);
        Serial.println("STALL_END");
      }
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

  Serial.println("READY lesson=10 PERIODIC_ANALOG_SAMPLING");
  Serial.print("WARMUP raw_code=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  Serial.print("CONFIG adc_bits=");
  Serial.print(ADC_RESOLUTION_BITS);
  Serial.print(" period_us=");
  Serial.print(SAMPLE_PERIOD_US);
  Serial.print(" injected_stall_ms=");
  Serial.println(INJECTED_STALL_MS);
  printHelp();
  Serial.println(
      "SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,"
      "lateness_us,missed_slots,total_missed_slots,raw_code,adc_status");

  // Start the stream after setup diagnostics are queued. Their remaining USB
  // cost is intentionally visible if it delays an early service point.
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
    const giga_learning::ValidatedAdcSample sample = readValidatedSample();
    const std::uint32_t service_finished_us =
        static_cast<std::uint32_t>(micros());
    if (sample.status != giga_learning::AdcSampleStatus::Valid) {
      ++invalid_adc_sample_count;
    }
    printSampleRow(decision, service_start_us, service_finished_us, sample);
  }

  reportScheduleFault();
  serviceOneCommand();
}

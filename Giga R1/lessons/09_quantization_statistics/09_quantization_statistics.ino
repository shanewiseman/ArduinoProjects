#include <Arduino.h>

#include "adc_sample.h"
#include "sample_batch.h"

#include <cstdint>

namespace {

using giga_learning::AdcSampleStatus;
using giga_learning::ValidatedAdcSample;
using giga_learning::SampleBatch;
using giga_learning::SampleBatchFault;
using giga_learning::SampleBatchState;
using giga_learning::SampleBatchSummary;
using giga_learning::SampleBatchSummaryStatus;
using giga_learning::beginSampleBatch;
using giga_learning::makeEmptySampleBatch;
using giga_learning::observeSample;
using giga_learning::summarizeSampleBatch;
using giga_learning::adcSampleStatusName;
using giga_learning::validateAdcSample;

constexpr pin_size_t ANALOG_INPUT_PIN = A0;
constexpr std::uint8_t ADC_PRESENTATION_BITS = 12U;
constexpr std::uint32_t BATCH_SAMPLE_COUNT = 256U;
constexpr std::uint32_t SERIAL_WAIT_LIMIT_MS = 2000U;

SampleBatch last_completed_batch = makeEmptySampleBatch();
bool has_completed_batch = false;
std::uint32_t completed_batch_number = 0U;
std::uint32_t invalid_command_count = 0U;

const char* sampleBatchFaultName(SampleBatchFault fault) {
  switch (fault) {
    case SampleBatchFault::None:
      return "NONE";
    case SampleBatchFault::InvalidTargetCount:
      return "INVALID_TARGET_COUNT";
    case SampleBatchFault::SampleBeforeStart:
      return "SAMPLE_BEFORE_START";
    case SampleBatchFault::InvalidSample:
      return "INVALID_SAMPLE";
    case SampleBatchFault::SampleAfterComplete:
      return "SAMPLE_AFTER_COMPLETE";
    case SampleBatchFault::InvalidModel:
      return "INVALID_MODEL";
    default:
      return "INVALID_FAULT";
  }
}

void printHelp() {
  Serial.println("COMMANDS b=batch_256 s=repeat_last_summary ?=help");
  Serial.println("CR_LF ignored; every other byte increments invalid_commands");
}

void printCompletedSummary(std::uint32_t batch_number,
                           const SampleBatch& batch,
                           const char* source) {
  const SampleBatchSummary summary = summarizeSampleBatch(batch);
  if (summary.status != SampleBatchSummaryStatus::Available) {
    Serial.print("SUMMARY_UNAVAILABLE source=");
    Serial.print(source);
    Serial.print(" status=");
    Serial.print(static_cast<unsigned int>(summary.status));
    Serial.print(" fault=");
    Serial.print(sampleBatchFaultName(summary.fault));
    Serial.print(" count=");
    Serial.println(summary.count);
    return;
  }

  Serial.print("BATCH_RESULT source=");
  Serial.print(source);
  Serial.print(" batch=");
  Serial.print(batch_number);
  Serial.print(" count=");
  Serial.print(summary.count);
  Serial.print(" min_code=");
  Serial.print(summary.minimum_code);
  Serial.print(" max_code=");
  Serial.print(summary.maximum_code);
  Serial.print(" peak_to_peak_codes=");
  Serial.print(summary.peak_to_peak_codes);
  Serial.print(" mean_code=");
  Serial.print(summary.mean_code, 6);
  Serial.print(" population_stddev_codes=");
  Serial.println(summary.population_standard_deviation_codes, 6);
}

void acquireAndReportBatch() {
  SampleBatch working = beginSampleBatch(BATCH_SAMPLE_COUNT);
  bool has_rejected_adc_result = false;
  int first_rejected_raw_result = 0;
  AdcSampleStatus first_rejected_adc_status = AdcSampleStatus::Valid;

  // This is deliberately a bounded, tight acquisition region. It contains no
  // per-sample Serial calls and promises no fixed interval between readings.
  for (std::uint32_t attempt = 0U;
       attempt < BATCH_SAMPLE_COUNT &&
       working.state == SampleBatchState::Collecting;
       ++attempt) {
    const int raw_reading = analogRead(ANALOG_INPUT_PIN);
    const ValidatedAdcSample sample =
        validateAdcSample(raw_reading, ADC_PRESENTATION_BITS);
    if (sample.status != AdcSampleStatus::Valid &&
        !has_rejected_adc_result) {
      has_rejected_adc_result = true;
      first_rejected_raw_result = raw_reading;
      first_rejected_adc_status = sample.status;
    }
    working = observeSample(working, sample);
  }

  if (working.state != SampleBatchState::Complete) {
    Serial.print("BATCH_FAULT fault=");
    Serial.print(sampleBatchFaultName(working.fault));
    Serial.print(" accepted_count=");
    Serial.print(working.count);
    Serial.print(" target_count=");
    Serial.print(working.target_count);
    Serial.print(" first_rejected_raw_result=");
    if (has_rejected_adc_result) {
      Serial.print(first_rejected_raw_result);
    } else {
      Serial.print("NA");
    }
    Serial.print(" first_rejected_adc_status=");
    if (has_rejected_adc_result) {
      Serial.print(adcSampleStatusName(first_rejected_adc_status));
    } else {
      Serial.print("NA");
    }
    Serial.println(" last_completed_preserved=true");
    return;
  }

  last_completed_batch = working;
  has_completed_batch = true;
  ++completed_batch_number;
  printCompletedSummary(completed_batch_number,
                        last_completed_batch,
                        "NEW_BATCH");
}

void repeatLastCompletedSummary() {
  if (!has_completed_batch) {
    Serial.println("SUMMARY_UNAVAILABLE reason=NO_COMPLETED_BATCH");
    return;
  }

  printCompletedSummary(completed_batch_number,
                        last_completed_batch,
                        "REPEAT");
}

void handleCommand(char command) {
  switch (command) {
    case 'b':
      acquireAndReportBatch();
      return;

    case 's':
      repeatLastCompletedSummary();
      return;

    case '?':
      printHelp();
      return;

    case '\r':
    case '\n':
      return;

    default:
      ++invalid_command_count;
      Serial.print("COMMAND_ERROR byte_decimal=");
      Serial.print(
          static_cast<unsigned int>(static_cast<unsigned char>(command)));
      Serial.print(" invalid_commands=");
      Serial.println(invalid_command_count);
      return;
  }
}

}  // namespace

void setup() {
  Serial.begin(115200);
  const std::uint32_t serial_wait_started_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - serial_wait_started_ms) <
             SERIAL_WAIT_LIMIT_MS) {
  }

  // Resolution is global Arduino-core configuration, owned here by setup().
  analogReadResolution(ADC_PRESENTATION_BITS);

  // The pinned core lazily initializes its AnalogIn wrapper on first use. This
  // conversion is labeled and excluded from every statistical batch.
  const int warmup_raw_reading = analogRead(ANALOG_INPUT_PIN);
  const ValidatedAdcSample warmup =
      validateAdcSample(warmup_raw_reading, ADC_PRESENTATION_BITS);

  Serial.println("Lesson 09: quantization and finite-batch statistics");
  Serial.print("BATCH_CONFIG input=A0 presentation_bits=");
  Serial.print(ADC_PRESENTATION_BITS);
  Serial.print(" target_count=");
  Serial.print(BATCH_SAMPLE_COUNT);
  Serial.println(" cadence=UNSPECIFIED");
  Serial.print("WARMUP excluded_from_batches=true raw_reading=");
  Serial.print(warmup_raw_reading);
  Serial.print(" status=");
  Serial.print(adcSampleStatusName(warmup.status));
  if (warmup.status == AdcSampleStatus::Valid) {
    Serial.print(" code=");
    Serial.print(warmup.raw_code);
  }
  Serial.println();
  printHelp();
}

void loop() {
  if (Serial.available() <= 0) {
    return;
  }

  // At most one command byte is dispatched per ordinary loop pass. Command b
  // then owns one explicitly bounded 256-conversion acquisition region.
  const int incoming = Serial.read();
  if (incoming >= 0) {
    handleCommand(static_cast<char>(incoming));
  }
}

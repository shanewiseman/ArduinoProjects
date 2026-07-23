// Lesson 11: compare a nominal code conversion with an explicit two-point
// calibration. Wiring: 3V3/GND across pot; wiper -> 1 kOhm -> A0.

#include <Arduino.h>

#include "adc_sample.h"
#include "calibration_provenance.h"
#include "linear_calibration.h"

constexpr pin_size_t ADC_INPUT_PIN = A0;
constexpr int ADC_RESOLUTION_BITS = 12;
constexpr std::uint32_t ADC_MAXIMUM_CODE = 4095;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000;

constexpr giga_learning::LinearCalibration NOMINAL_CALIBRATION{
    0, ADC_MAXIMUM_CODE, 0, 3300000};

// Replace all four values with your two recorded fit points before changing
// this provenance enum. The checked-in values are not measured evidence.
constexpr giga_learning::CalibrationProvenance ACTIVE_PROVENANCE =
    giga_learning::CalibrationProvenance::NominalPlaceholder;
constexpr giga_learning::LinearCalibration ACTIVE_CALIBRATION{
    0, ADC_MAXIMUM_CODE, 0, 3300000};

std::uint32_t sample_sequence = 0;
std::uint32_t invalid_adc_sample_count = 0;
std::uint32_t clamped_low_count = 0;
std::uint32_t clamped_high_count = 0;
std::uint32_t rejected_command_count = 0;

// --------------------------- Input adapter ----------------------------

giga_learning::ValidatedAdcSample readValidatedSample() {
  return giga_learning::validateAdcSample(
      analogRead(ADC_INPUT_PIN), ADC_RESOLUTION_BITS);
}

// ------------------------ Diagnostics adapter -------------------------

void printCalibrationRecord(const char* name,
                            const giga_learning::LinearCalibration& record) {
  const giga_learning::CalibrationValidation validation =
      giga_learning::validateCalibration(record);
  Serial.print("CALIBRATION name=");
  Serial.print(name);
  Serial.print(" low_code=");
  Serial.print(record.low_code);
  Serial.print(" high_code=");
  Serial.print(record.high_code);
  Serial.print(" low_uv=");
  Serial.print(record.low_microvolts);
  Serial.print(" high_uv=");
  Serial.print(record.high_microvolts);
  Serial.print(" valid=");
  Serial.print(validation.valid ? 1 : 0);
  Serial.print(" fault=");
  Serial.println(giga_learning::calibrationFaultName(validation.fault));
}

void printConfiguration() {
  Serial.print("CONFIG adc_bits=");
  Serial.print(ADC_RESOLUTION_BITS);
  Serial.print(" provenance=");
  Serial.println(giga_learning::calibrationProvenanceName(
      ACTIVE_PROVENANCE));
  printCalibrationRecord("NOMINAL", NOMINAL_CALIBRATION);
  printCalibrationRecord("ACTIVE", ACTIVE_CALIBRATION);
}

void printHelp() {
  Serial.println("COMMANDS s=sample c=configuration ?=help CR/LF=ignored");
}

void printSample() {
  const giga_learning::ValidatedAdcSample sample = readValidatedSample();
  const std::uint32_t sequence = sample_sequence++;

  Serial.print("SAMPLE,");
  Serial.print(sequence);
  Serial.print(',');
  Serial.print(sample.raw_code);
  Serial.print(',');

  if (sample.status != giga_learning::AdcSampleStatus::Valid) {
    ++invalid_adc_sample_count;
    Serial.print("NA,");
    Serial.print(giga_learning::adcSampleStatusName(sample.status));
    Serial.print(",NA,NA,NOT_APPLIED,");
    Serial.println(giga_learning::calibrationProvenanceName(
        ACTIVE_PROVENANCE));
    return;
  }

  const std::uint32_t trusted_code =
      static_cast<std::uint32_t>(sample.raw_code);
  const giga_learning::CalibrationResult nominal =
      giga_learning::applyCalibration(NOMINAL_CALIBRATION, trusted_code);
  const giga_learning::ProvenanceCalibrationResult calibrated =
      giga_learning::applyProvenanceCalibration(
          ACTIVE_CALIBRATION, ACTIVE_PROVENANCE, trusted_code);

  if (calibrated.has_value &&
      calibrated.calibration.status ==
          giga_learning::CalibrationStatus::ClampedLow) {
    ++clamped_low_count;
  } else if (calibrated.has_value &&
             calibrated.calibration.status ==
                 giga_learning::CalibrationStatus::ClampedHigh) {
    ++clamped_high_count;
  }

  Serial.print(trusted_code);
  Serial.print(',');
  Serial.print(giga_learning::adcSampleStatusName(sample.status));
  Serial.print(',');
  Serial.print(nominal.microvolts);
  Serial.print(',');
  if (calibrated.has_value) {
    Serial.print(calibrated.calibration.microvolts);
  } else {
    Serial.print("NA");
  }
  Serial.print(',');
  if (calibrated.has_value) {
    Serial.print(giga_learning::calibrationStatusName(
        calibrated.calibration.status));
  } else {
    Serial.print(giga_learning::provenanceCalibrationStatusName(
        calibrated.status));
  }
  Serial.print(',');
  Serial.println(giga_learning::calibrationProvenanceName(
      ACTIVE_PROVENANCE));
}

void printStatus() {
  Serial.print("STATUS attempts=");
  Serial.print(sample_sequence);
  Serial.print(" invalid_adc_samples=");
  Serial.print(invalid_adc_sample_count);
  Serial.print(" clamped_low=");
  Serial.print(clamped_low_count);
  Serial.print(" clamped_high=");
  Serial.print(clamped_high_count);
  Serial.print(" rejected_commands=");
  Serial.println(rejected_command_count);
}

void serviceOneCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  switch (command) {
    case 's':
    case 'S':
      printSample();
      return;
    case 'c':
    case 'C':
      printConfiguration();
      printStatus();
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

  Serial.println("READY lesson=11 TWO_POINT_CALIBRATION");
  Serial.print("WARMUP raw_code=");
  Serial.print(warmup.raw_code);
  Serial.print(" status=");
  Serial.println(giga_learning::adcSampleStatusName(warmup.status));
  printConfiguration();
  printHelp();
  Serial.println(
      "SAMPLE,sequence,raw_api_result,raw_code,adc_status,nominal_uv,"
      "calibrated_uv,calibration_status,provenance");
}

void loop() {
  serviceOneCommand();
}

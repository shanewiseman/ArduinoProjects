// Lesson 14: analogWrite() selects the true DAC on DAC0/A12.
// Measurement node: DAC0 relative to GND. See docs/stage-2-hardware.md.

#include <Arduino.h>

#include <limits.h>

#include "adc_sample.h"
#include "dac_command.h"
#include "output_controller.h"
#include "output_mapping.h"

constexpr pin_size_t DAC_OUTPUT_PIN = DAC_0;
constexpr pin_size_t LOOPBACK_ADC_PIN = A1;
constexpr int DAC_RESOLUTION_BITS = 12;
constexpr int LOOPBACK_ADC_RESOLUTION_BITS = 12;
constexpr std::uint32_t DAC_MAXIMUM_CODE =
    (UINT32_C(1) << DAC_RESOLUTION_BITS) - UINT32_C(1);
constexpr bool ENABLE_ADC_LOOPBACK = false;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000U;

static_assert(DAC_0 == A12, "this lesson requires the DAC0/A12 alias");
static_assert(DAC_MAXIMUM_CODE <= static_cast<std::uint32_t>(INT_MAX),
              "analogWrite() accepts an int output code");

struct LoopbackState {
  std::uint32_t valid_readback_count;
  std::uint32_t invalid_readback_count;
  bool adc_warmup_performed;
  bool adc_warmup_valid;
};

giga_learning::OutputControllerModel output_controller =
    giga_learning::makeOutputController(DAC_MAXIMUM_CODE);

LoopbackState loopback_state{
    0U,
    0U,
    false,
    false,
};

void incrementSaturating(std::uint32_t& counter) {
  if (counter != UINT32_MAX) {
    ++counter;
  }
}

// --------------------------- Output adapter ----------------------------

void configureDacDefinedZeroCode() {
  // Write resolution is process-global in the Arduino core. This sketch owns
  // it and establishes a DAC code of zero before opening or waiting for USB.
  analogWriteResolution(DAC_RESOLUTION_BITS);
  analogWrite(DAC_OUTPUT_PIN, 0);
}

void commitControllerAction(
    const giga_learning::OutputControllerTransition& transition) {
  if (transition.action == giga_learning::OutputControllerAction::WriteCode) {
    analogWrite(DAC_OUTPUT_PIN, static_cast<int>(transition.code));
  } else if (transition.action ==
             giga_learning::OutputControllerAction::ForceZero) {
    analogWrite(DAC_OUTPUT_PIN, 0);
  }
}

// -------------------------- Loopback adapter ---------------------------

void prepareOptionalLoopback() {
  if (!ENABLE_ADC_LOOPBACK) {
    return;
  }

  // Only enable this branch after powering down and wiring DAC0 -> 1 kOhm ->
  // A1 exactly as documented. This read is first-use warm-up, not calibration.
  analogReadResolution(LOOPBACK_ADC_RESOLUTION_BITS);
  loopback_state.adc_warmup_performed = true;
  const giga_learning::ValidatedAdcSample warmup =
      giga_learning::validateAdcSample(
          analogRead(LOOPBACK_ADC_PIN), LOOPBACK_ADC_RESOLUTION_BITS);
  loopback_state.adc_warmup_valid =
      warmup.status == giga_learning::AdcSampleStatus::Valid;
}

// ------------------------- Diagnostics adapter -------------------------

void printLevelPercent(std::uint32_t permille) {
  Serial.print(permille / 10U);
  Serial.print('.');
  Serial.print(permille % 10U);
}

void printHelp() {
  Serial.println("COMMANDS one_byte_each");
  Serial.println("  0 -> level=0.0%   code=0");
  Serial.println("  1 -> level=25.0%  code=1024");
  Serial.println("  2 -> level=50.0%  code=2048");
  Serial.println("  3 -> level=75.0%  code=3071");
  Serial.println("  4 -> level=100.0% code=4095");
  Serial.println("  r -> one optional A1 loopback read");
  Serial.println("  s -> status");
  Serial.println("  ? -> help");
  Serial.println("  CR/LF -> ignored");
}

void printStatus() {
  Serial.print("STATUS pin=DAC0/A12 requested_permille=");
  Serial.print(output_controller.last_requested_permille);
  Serial.print(" requested_percent=");
  printLevelPercent(output_controller.last_requested_permille);
  Serial.print(" output_code=");
  Serial.print(output_controller.applied_output_code);
  Serial.print(" output_max=");
  Serial.print(output_controller.maximum_code);
  Serial.print(" applied_commands=");
  Serial.print(output_controller.applied_request_count);
  Serial.print(" rejected_bytes=");
  Serial.print(output_controller.rejected_byte_count);
  Serial.print(" loopback_enabled=");
  Serial.print(ENABLE_ADC_LOOPBACK ? 1 : 0);
  Serial.print(" adc_warmup_performed=");
  Serial.print(loopback_state.adc_warmup_performed ? 1 : 0);
  Serial.print(" adc_warmup_valid=");
  Serial.print(loopback_state.adc_warmup_valid ? 1 : 0);
  Serial.print(" valid_readbacks=");
  Serial.print(loopback_state.valid_readback_count);
  Serial.print(" invalid_readbacks=");
  Serial.print(loopback_state.invalid_readback_count);
  Serial.print(" fault=");
  Serial.print(output_controller.state ==
                       giga_learning::OutputControllerState::Fault
                   ? 1
                   : 0);
  Serial.print(" controller_fault=");
  Serial.print(giga_learning::outputControllerFaultName(
      output_controller.fault));
  Serial.print(" mapping_status=");
  Serial.println(giga_learning::outputMappingStatusName(
      output_controller.mapping_status));
}

void reportRejectedByte(std::uint8_t received_byte) {
  Serial.print("REJECTED byte_hex=0x");
  if (received_byte < 0x10U) {
    Serial.print('0');
  }
  Serial.print(received_byte, HEX);
  Serial.print(" rejected_bytes=");
  Serial.print(output_controller.rejected_byte_count);
  Serial.print(" output_unchanged_code=");
  Serial.println(output_controller.applied_output_code);
}

void reportOptionalReadback() {
  if (!ENABLE_ADC_LOOPBACK) {
    // Deliberately do not call analogRead(A1): an unwired input may float.
    Serial.println(
        "READBACK loopback_enabled=0 sample_taken=0 "
        "reason=disabled_until_powered_off_wiring");
    return;
  }

  // Exactly one observation is taken for each 'r'. It does not change DAC
  // state, even if the observation is outside the declared ADC code range.
  const giga_learning::ValidatedAdcSample sample =
      giga_learning::validateAdcSample(
          analogRead(LOOPBACK_ADC_PIN), LOOPBACK_ADC_RESOLUTION_BITS);
  if (sample.status != giga_learning::AdcSampleStatus::Valid) {
    incrementSaturating(loopback_state.invalid_readback_count);
    Serial.print("READBACK_ERROR loopback_enabled=1 raw_api_result=");
    Serial.print(sample.raw_code);
    Serial.print(" adc_status=");
    Serial.print(giga_learning::adcSampleStatusName(sample.status));
    Serial.println(" output_unchanged=1");
    return;
  }

  incrementSaturating(loopback_state.valid_readback_count);
  const std::int32_t code_delta =
      static_cast<std::int32_t>(sample.raw_code) -
      static_cast<std::int32_t>(output_controller.applied_output_code);
  Serial.print("READBACK loopback_enabled=1 sample_taken=1 adc_pin=A1");
  Serial.print(" adc_code=");
  Serial.print(sample.raw_code);
  Serial.print(" adc_status=");
  Serial.print(giga_learning::adcSampleStatusName(sample.status));
  Serial.print(" commanded_dac_code=");
  Serial.print(output_controller.applied_output_code);
  Serial.print(" delta_codes=");
  Serial.print(code_delta);
  Serial.println(" independent_calibration=0");
}

// --------------------------- Policy adapter ----------------------------

void applyLevelRequest(std::uint32_t requested_permille) {
  const giga_learning::OutputControllerTransition transition =
      giga_learning::requestOutputPermille(
          output_controller, requested_permille);
  output_controller = transition.model;
  commitControllerAction(transition);

  if (transition.status ==
      giga_learning::OutputControllerTransitionStatus::IgnoredWhileFaulted) {
    Serial.print("IGNORED_FAULT requested_permille=");
    Serial.print(requested_permille);
    Serial.println(" output_code=0");
    return;
  }
  if (transition.status ==
      giga_learning::OutputControllerTransitionStatus::Faulted) {
    Serial.print("FAULT_LATCHED controller_fault=");
    Serial.print(giga_learning::outputControllerFaultName(
        output_controller.fault));
    Serial.print(" mapping_status=");
    Serial.print(giga_learning::outputMappingStatusName(
        output_controller.mapping_status));
    Serial.println(" output_code=0");
    return;
  }

  Serial.print("APPLIED requested_permille=");
  Serial.print(requested_permille);
  Serial.print(" requested_percent=");
  printLevelPercent(requested_permille);
  Serial.print(" output_code=");
  Serial.print(transition.code);
  Serial.println(" physical_measurement_pending=1");
}

void handleReceivedByte(std::uint8_t received_byte) {
  const giga_learning::DacCommand command =
      giga_learning::decodeDacCommand(received_byte);

  switch (command.kind) {
    case giga_learning::DacCommandKind::LevelRequest:
      applyLevelRequest(command.requested_permille);
      return;
    case giga_learning::DacCommandKind::StatusRequest:
      printStatus();
      return;
    case giga_learning::DacCommandKind::HelpRequest:
      printHelp();
      return;
    case giga_learning::DacCommandKind::ReadbackRequest:
      reportOptionalReadback();
      return;
    case giga_learning::DacCommandKind::IgnoredLineEnding:
      return;
    case giga_learning::DacCommandKind::Rejected:
      {
        const giga_learning::OutputControllerTransition transition =
            giga_learning::recordRejectedOutputByte(output_controller);
        output_controller = transition.model;
        commitControllerAction(transition);
        if (transition.status ==
            giga_learning::OutputControllerTransitionStatus::
                RejectedByteRecorded) {
          reportRejectedByte(received_byte);
        } else {
          Serial.print("FAULT_LATCHED controller_fault=");
          Serial.print(giga_learning::outputControllerFaultName(
              output_controller.fault));
          Serial.println(" output_code=0");
        }
      }
      return;
  }
}

void setup() {
  // Establish output code 0 before the bounded wait for a USB host.
  configureDacDefinedZeroCode();
  prepareOptionalLoopback();

  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // This is the lesson's one bounded startup wait.
  }

  Serial.println("READY lesson=14 TRUE_DAC_OUTPUT");
  Serial.print("CONFIG pin=DAC0/A12 resolution_bits=");
  Serial.print(DAC_RESOLUTION_BITS);
  Serial.print(" output_max=");
  Serial.print(DAC_MAXIMUM_CODE);
  Serial.print(" loopback_enabled=");
  Serial.print(ENABLE_ADC_LOOPBACK ? 1 : 0);
  Serial.println(" physical_measurement_pending=1");
  printHelp();
  printStatus();
}

void loop() {
  // At most one delivered byte is handled per pass. Serial formatting may
  // block; this lesson does not claim a command-response timing guarantee.
  if (Serial.available() > 0) {
    handleReceivedByte(static_cast<std::uint8_t>(Serial.read()));
  }
}

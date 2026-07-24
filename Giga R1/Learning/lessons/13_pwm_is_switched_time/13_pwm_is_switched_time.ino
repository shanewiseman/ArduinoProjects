// Lesson 13: PWM is switched time, not a continuously variable voltage.
// Measurement node: D3 relative to GND. See docs/stage-2-hardware.md.

#include <Arduino.h>

#include <limits.h>

#include "output_controller.h"
#include "output_mapping.h"
#include "pwm_command.h"

constexpr pin_size_t PWM_PIN = D3;
constexpr int PWM_RESOLUTION_BITS = 12;
constexpr std::uint32_t PWM_MAXIMUM_CODE =
    (UINT32_C(1) << PWM_RESOLUTION_BITS) - UINT32_C(1);
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr std::uint32_t SERIAL_WAIT_TIMEOUT_MS = 2000U;
constexpr std::uint32_t EXPECTED_PWM_PERIOD_US = 2000U;
constexpr std::uint32_t EXPECTED_PWM_FREQUENCY_HZ = 500U;

static_assert(PWM_MAXIMUM_CODE <= static_cast<std::uint32_t>(INT_MAX),
              "analogWrite() accepts an int output code");

giga_learning::OutputControllerModel output_controller =
    giga_learning::makeOutputController(PWM_MAXIMUM_CODE);

// --------------------------- Output adapter ----------------------------

void configurePwmSafeLow() {
  // Request LOW before and after changing direction. Physical startup behavior
  // still belongs in the measurement record; source order is not a scope trace.
  digitalWrite(PWM_PIN, LOW);
  pinMode(PWM_PIN, OUTPUT);
  digitalWrite(PWM_PIN, LOW);

  // This setting is process-global in the Arduino core. This sketch is its only
  // owner and sets it once before any analogWrite() call.
  analogWriteResolution(PWM_RESOLUTION_BITS);
  analogWrite(PWM_PIN, 0);
}

void commitControllerAction(
    const giga_learning::OutputControllerTransition& transition) {
  if (transition.action == giga_learning::OutputControllerAction::WriteCode) {
    analogWrite(PWM_PIN, static_cast<int>(transition.code));
  } else if (transition.action ==
             giga_learning::OutputControllerAction::ForceZero) {
    analogWrite(PWM_PIN, 0);
  }
}

// ------------------------- Diagnostics adapter -------------------------

void printDutyPercent(std::uint32_t permille) {
  Serial.print(permille / 10U);
  Serial.print('.');
  Serial.print(permille % 10U);
}

void printHelp() {
  Serial.println("COMMANDS one_byte_each");
  Serial.println("  0 -> duty=0.0%   code=0");
  Serial.println("  1 -> duty=25.0%  code=1024");
  Serial.println("  2 -> duty=50.0%  code=2048");
  Serial.println("  3 -> duty=75.0%  code=3071");
  Serial.println("  4 -> duty=100.0% code=4095");
  Serial.println("  s -> status");
  Serial.println("  ? -> help");
  Serial.println("  CR/LF -> ignored");
}

void printStatus() {
  Serial.print("STATUS pin=D3 requested_permille=");
  Serial.print(output_controller.last_requested_permille);
  Serial.print(" requested_percent=");
  printDutyPercent(output_controller.last_requested_permille);
  Serial.print(" output_code=");
  Serial.print(output_controller.applied_output_code);
  Serial.print(" output_max=");
  Serial.print(output_controller.maximum_code);
  Serial.print(" applied_commands=");
  Serial.print(output_controller.applied_request_count);
  Serial.print(" rejected_bytes=");
  Serial.print(output_controller.rejected_byte_count);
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

// --------------------------- Policy adapter ----------------------------

void applyDutyRequest(std::uint32_t requested_permille) {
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
  printDutyPercent(requested_permille);
  Serial.print(" output_code=");
  Serial.println(transition.code);
}

void handleReceivedByte(std::uint8_t received_byte) {
  const giga_learning::PwmCommand command =
      giga_learning::decodePwmCommand(received_byte);

  switch (command.kind) {
    case giga_learning::PwmCommandKind::DutyRequest:
      applyDutyRequest(command.requested_permille);
      return;
    case giga_learning::PwmCommandKind::StatusRequest:
      printStatus();
      return;
    case giga_learning::PwmCommandKind::HelpRequest:
      printHelp();
      return;
    case giga_learning::PwmCommandKind::IgnoredLineEnding:
      return;
    case giga_learning::PwmCommandKind::Rejected:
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
  // Establish the output policy before waiting for a host to open USB serial.
  configurePwmSafeLow();

  Serial.begin(SERIAL_BAUD);
  const std::uint32_t wait_started_at_ms = millis();
  while (!Serial &&
         static_cast<std::uint32_t>(millis() - wait_started_at_ms) <
             SERIAL_WAIT_TIMEOUT_MS) {
    // This is the lesson's one bounded startup wait.
  }

  Serial.println("READY lesson=13 PWM_IS_SWITCHED_TIME");
  Serial.print("CONFIG pin=D3 resolution_bits=");
  Serial.print(PWM_RESOLUTION_BITS);
  Serial.print(" output_max=");
  Serial.print(PWM_MAXIMUM_CODE);
  Serial.print(" core_expected_frequency_hz=");
  Serial.print(EXPECTED_PWM_FREQUENCY_HZ);
  Serial.print(" core_expected_period_us=");
  Serial.print(EXPECTED_PWM_PERIOD_US);
  Serial.println(" physical_measurement_pending=1");
  printHelp();
  printStatus();
}

void loop() {
  // At most one delivered byte is handled per pass. Serial formatting may block;
  // this lesson measures the output waveform, not a loop-response guarantee.
  if (Serial.available() > 0) {
    handleReceivedByte(static_cast<std::uint8_t>(Serial.read()));
  }
}

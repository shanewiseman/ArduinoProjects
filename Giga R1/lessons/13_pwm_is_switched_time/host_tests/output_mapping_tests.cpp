#include "../output_mapping.h"
#include "../output_controller.h"
#include "../pwm_command.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

using giga_learning::OutputMappingResult;
using giga_learning::OutputMappingStatus;
using giga_learning::OutputControllerAction;
using giga_learning::OutputControllerFault;
using giga_learning::OutputControllerState;
using giga_learning::OutputControllerTransitionStatus;
using giga_learning::PERMILLE_FULL_SCALE;
using giga_learning::PwmCommand;
using giga_learning::PwmCommandKind;
using giga_learning::decodePwmCommand;
using giga_learning::mapPermilleToOutputCode;
using giga_learning::makeOutputController;
using giga_learning::outputMappingStatusName;
using giga_learning::recordRejectedOutputByte;
using giga_learning::requestOutputPermille;

namespace {

constexpr std::uint32_t MAXIMUM_12_BIT_CODE = 4095U;
int failure_count = 0;

void check(bool condition,
           const char* expression,
           const char* test_name,
           int line) {
  if (condition) {
    return;
  }

  ++failure_count;
  std::cerr << "FAIL: " << test_name << " line=" << line
            << " check=" << expression << '\n';
}

#define CHECK(test_name, expression) \
  check((expression), #expression, (test_name), __LINE__)

void expectMapping(const char* test,
                   std::uint32_t requested_permille,
                   std::uint32_t maximum_code,
                   OutputMappingStatus expected_status,
                   std::uint32_t expected_code) {
  const OutputMappingResult actual =
      mapPermilleToOutputCode(requested_permille, maximum_code);
  CHECK(test, actual.status == expected_status);
  CHECK(test, actual.code == expected_code);
}

void expectCommand(const char* test,
                   std::uint8_t received_byte,
                   PwmCommandKind expected_kind,
                   std::uint32_t expected_permille) {
  const PwmCommand actual = decodePwmCommand(received_byte);
  CHECK(test, actual.kind == expected_kind);
  CHECK(test, actual.requested_permille == expected_permille);
}

void testEndpoints() {
  const char* test = "mapping includes both endpoints";
  expectMapping(test, 0U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 0U);
  expectMapping(test, PERMILLE_FULL_SCALE, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, MAXIMUM_12_BIT_CODE);
}

void testTwelveBitQuarterPointsRoundToNearest() {
  const char* test = "12-bit quarter points use exact nearest-code policy";

  // 4095 * 0.25 = 1023.75 -> 1024
  expectMapping(test, 250U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 1024U);
  // 4095 * 0.50 = 2047.5 -> 2048 (ties round upward)
  expectMapping(test, 500U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 2048U);
  // 4095 * 0.75 = 3071.25 -> 3071
  expectMapping(test, 750U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 3071U);
}

void testMappingRejectsInvalidInputsDeterministically() {
  const char* range_test = "out-of-range permille is rejected";
  expectMapping(range_test, 1001U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::PermilleOutOfRange, 0U);
  expectMapping(range_test, std::numeric_limits<std::uint32_t>::max(),
                MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::PermilleOutOfRange, 0U);

  const char* maximum_test = "zero maximum is rejected";
  expectMapping(maximum_test, 500U, 0U,
                OutputMappingStatus::InvalidMaximum, 0U);

  const char* precedence_test =
      "invalid maximum has deterministic precedence over invalid permille";
  expectMapping(precedence_test, 1001U, 0U,
                OutputMappingStatus::InvalidMaximum, 0U);

  CHECK(maximum_test,
        outputMappingStatusName(OutputMappingStatus::InvalidMaximum) ==
            std::string("INVALID_MAXIMUM"));
  CHECK(range_test,
        outputMappingStatusName(OutputMappingStatus::PermilleOutOfRange) ==
            std::string("PERMILLE_OUT_OF_RANGE"));
}

void testCommandProtocol() {
  const char* duty_test = "digits decode to the five duty requests";
  expectCommand(duty_test, '0', PwmCommandKind::DutyRequest, 0U);
  expectCommand(duty_test, '1', PwmCommandKind::DutyRequest, 250U);
  expectCommand(duty_test, '2', PwmCommandKind::DutyRequest, 500U);
  expectCommand(duty_test, '3', PwmCommandKind::DutyRequest, 750U);
  expectCommand(duty_test, '4', PwmCommandKind::DutyRequest, 1000U);

  const char* query_test = "status and help bytes remain distinct intents";
  expectCommand(query_test, 's', PwmCommandKind::StatusRequest, 0U);
  expectCommand(query_test, '?', PwmCommandKind::HelpRequest, 0U);

  const char* line_test = "CR and LF are ignored explicitly";
  expectCommand(line_test, '\r', PwmCommandKind::IgnoredLineEnding, 0U);
  expectCommand(line_test, '\n', PwmCommandKind::IgnoredLineEnding, 0U);

  const char* malformed_test = "all other sampled bytes are rejected";
  expectCommand(malformed_test, '5', PwmCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 'S', PwmCommandKind::Rejected, 0U);
  expectCommand(malformed_test, ' ', PwmCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 0U, PwmCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 0xFFU, PwmCommandKind::Rejected, 0U);
}

void testCommandDecoderExhaustivelyClassifiesAllBytes() {
  const char* test = "every possible byte has the documented classification";
  for (std::uint32_t value = 0U; value <= 0xFFU; ++value) {
    const std::uint8_t byte = static_cast<std::uint8_t>(value);
    const PwmCommand command = decodePwmCommand(byte);
    const bool is_duty = byte >= '0' && byte <= '4';
    const bool is_status = byte == 's';
    const bool is_help = byte == '?';
    const bool is_line_ending = byte == '\r' || byte == '\n';

    if (is_duty) {
      CHECK(test, command.kind == PwmCommandKind::DutyRequest);
      CHECK(test, command.requested_permille ==
                      static_cast<std::uint32_t>(byte - '0') * 250U);
    } else if (is_status) {
      CHECK(test, command.kind == PwmCommandKind::StatusRequest);
    } else if (is_help) {
      CHECK(test, command.kind == PwmCommandKind::HelpRequest);
    } else if (is_line_ending) {
      CHECK(test, command.kind == PwmCommandKind::IgnoredLineEnding);
    } else {
      CHECK(test, command.kind == PwmCommandKind::Rejected);
    }
  }
}

void testControllerCommitsAndRejectsTransactionally() {
  const char* test = "controller separates policy transition from pin write";
  auto model = makeOutputController(MAXIMUM_12_BIT_CODE);
  CHECK(test, model.state == OutputControllerState::Ready);

  const auto applied = requestOutputPermille(model, 500U);
  CHECK(test, applied.status == OutputControllerTransitionStatus::Applied);
  CHECK(test, applied.action == OutputControllerAction::WriteCode);
  CHECK(test, applied.code == 2048U);
  CHECK(test, applied.model.applied_output_code == 2048U);
  CHECK(test, applied.model.last_requested_permille == 500U);
  CHECK(test, applied.model.applied_request_count == 1U);

  const auto rejected = recordRejectedOutputByte(applied.model);
  CHECK(test, rejected.status ==
                  OutputControllerTransitionStatus::RejectedByteRecorded);
  CHECK(test, rejected.action == OutputControllerAction::NoWrite);
  CHECK(test, rejected.model.rejected_byte_count == 1U);
  CHECK(test, rejected.model.applied_output_code == 2048U);
  CHECK(test, rejected.model.last_requested_permille == 500U);
}

void testControllerFaultForcesZeroAndLatches() {
  const char* test = "mapping failure forces zero and latches first fault";
  const auto ready = makeOutputController(MAXIMUM_12_BIT_CODE);
  const auto fault = requestOutputPermille(ready, 1001U);
  CHECK(test, fault.status == OutputControllerTransitionStatus::Faulted);
  CHECK(test, fault.action == OutputControllerAction::ForceZero);
  CHECK(test, fault.code == 0U);
  CHECK(test, fault.model.state == OutputControllerState::Fault);
  CHECK(test, fault.model.fault == OutputControllerFault::MappingFailure);
  CHECK(test, fault.model.mapping_status ==
                  OutputMappingStatus::PermilleOutOfRange);
  CHECK(test, fault.model.applied_output_code == 0U);

  const auto ignored = requestOutputPermille(fault.model, 500U);
  CHECK(test, ignored.status ==
                  OutputControllerTransitionStatus::IgnoredWhileFaulted);
  CHECK(test, ignored.action == OutputControllerAction::NoWrite);
  CHECK(test, ignored.model.fault == fault.model.fault);
  CHECK(test, ignored.model.mapping_status == fault.model.mapping_status);
  CHECK(test, ignored.model.applied_request_count == 0U);
}

void testControllerDefendsCorruptStateAndCounterLimits() {
  const char* corrupt_test = "corrupt controller state forces zero";
  auto corrupt = makeOutputController(MAXIMUM_12_BIT_CODE);
  corrupt.applied_output_code = MAXIMUM_12_BIT_CODE + 1U;
  const auto fault = requestOutputPermille(corrupt, 500U);
  CHECK(corrupt_test,
        fault.model.fault == OutputControllerFault::InvalidState);
  CHECK(corrupt_test, fault.action == OutputControllerAction::ForceZero);

  auto inconsistent = makeOutputController(MAXIMUM_12_BIT_CODE);
  inconsistent.last_requested_permille = 500U;
  inconsistent.applied_output_code = 1024U;
  const auto request_fault = requestOutputPermille(inconsistent, 250U);
  CHECK(corrupt_test,
        request_fault.model.fault == OutputControllerFault::InvalidState);
  CHECK(corrupt_test,
        request_fault.action == OutputControllerAction::ForceZero);

  const auto rejection_fault = recordRejectedOutputByte(inconsistent);
  CHECK(corrupt_test,
        rejection_fault.model.fault == OutputControllerFault::InvalidState);
  CHECK(corrupt_test,
        rejection_fault.action == OutputControllerAction::ForceZero);

  const char* maximum_test = "zero maximum faults construction";
  const auto invalid = makeOutputController(0U);
  CHECK(maximum_test, invalid.state == OutputControllerState::Fault);
  CHECK(maximum_test,
        invalid.fault == OutputControllerFault::MappingFailure);
  CHECK(maximum_test,
        invalid.mapping_status == OutputMappingStatus::InvalidMaximum);

  const char* saturation_test = "diagnostic counters saturate";
  auto saturated = makeOutputController(MAXIMUM_12_BIT_CODE);
  saturated.applied_request_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto applied = requestOutputPermille(saturated, 250U);
  CHECK(saturation_test,
        applied.model.applied_request_count ==
            std::numeric_limits<std::uint32_t>::max());
  saturated = applied.model;
  saturated.rejected_byte_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto rejected = recordRejectedOutputByte(saturated);
  CHECK(saturation_test,
        rejected.model.rejected_byte_count ==
            std::numeric_limits<std::uint32_t>::max());
}

void testMappingDoesNotDependOnDiagnosticCounters() {
  const char* test = "mapping is independent of command counters";
  const OutputMappingResult before =
      mapPermilleToOutputCode(500U, MAXIMUM_12_BIT_CODE);

  std::uint32_t simulated_rejected_count = 0U;
  const std::uint8_t malformed_bytes[] = {'x', '9', 'S', 0xFFU};
  for (const std::uint8_t byte : malformed_bytes) {
    if (decodePwmCommand(byte).kind == PwmCommandKind::Rejected) {
      ++simulated_rejected_count;
    }
  }

  const OutputMappingResult after =
      mapPermilleToOutputCode(500U, MAXIMUM_12_BIT_CODE);
  CHECK(test, simulated_rejected_count == 4U);
  CHECK(test, before.status == OutputMappingStatus::Ok);
  CHECK(test, after.status == before.status);
  CHECK(test, after.code == before.code);
}

void testMaximumUint32IsOverflowSafe() {
  const char* test = "mapping supports UINT32_MAX without overflow";
  constexpr std::uint32_t maximum =
      std::numeric_limits<std::uint32_t>::max();

  expectMapping(test, 0U, maximum, OutputMappingStatus::Ok, 0U);
  expectMapping(test, 250U, maximum, OutputMappingStatus::Ok,
                UINT32_C(1073741824));
  expectMapping(test, 500U, maximum, OutputMappingStatus::Ok,
                UINT32_C(2147483648));
  expectMapping(test, 750U, maximum, OutputMappingStatus::Ok,
                UINT32_C(3221225471));
  expectMapping(test, 1000U, maximum, OutputMappingStatus::Ok, maximum);
}

}  // namespace

int main() {
  testEndpoints();
  testTwelveBitQuarterPointsRoundToNearest();
  testMappingRejectsInvalidInputsDeterministically();
  testCommandProtocol();
  testCommandDecoderExhaustivelyClassifiesAllBytes();
  testControllerCommitsAndRejectsTransactionally();
  testControllerFaultForcesZeroAndLatches();
  testControllerDefendsCorruptStateAndCounterLimits();
  testMappingDoesNotDependOnDiagnosticCounters();
  testMaximumUint32IsOverflowSafe();

  if (failure_count != 0) {
    std::cerr << failure_count << " output-mapping test(s) failed\n";
    return 1;
  }

  std::cout << "All Lesson 13 output-mapping tests passed\n";
  return 0;
}

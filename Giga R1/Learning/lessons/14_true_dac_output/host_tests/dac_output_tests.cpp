#include "../dac_command.h"
#include "../output_controller.h"
#include "../output_mapping.h"

#include <cstdint>
#include <iostream>
#include <limits>
#include <string>

using giga_learning::DacCommand;
using giga_learning::DacCommandKind;
using giga_learning::OutputMappingResult;
using giga_learning::OutputMappingStatus;
using giga_learning::OutputControllerAction;
using giga_learning::OutputControllerFault;
using giga_learning::OutputControllerState;
using giga_learning::OutputControllerTransitionStatus;
using giga_learning::PERMILLE_FULL_SCALE;
using giga_learning::decodeDacCommand;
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
                   DacCommandKind expected_kind,
                   std::uint32_t expected_permille) {
  const DacCommand actual = decodeDacCommand(received_byte);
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

  expectMapping(test, 250U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 1024U);
  expectMapping(test, 500U, MAXIMUM_12_BIT_CODE,
                OutputMappingStatus::Ok, 2048U);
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
  const char* level_test = "digits decode to five DAC level requests";
  expectCommand(level_test, '0', DacCommandKind::LevelRequest, 0U);
  expectCommand(level_test, '1', DacCommandKind::LevelRequest, 250U);
  expectCommand(level_test, '2', DacCommandKind::LevelRequest, 500U);
  expectCommand(level_test, '3', DacCommandKind::LevelRequest, 750U);
  expectCommand(level_test, '4', DacCommandKind::LevelRequest, 1000U);

  const char* query_test =
      "status help and readback remain distinct intents";
  expectCommand(query_test, 's', DacCommandKind::StatusRequest, 0U);
  expectCommand(query_test, '?', DacCommandKind::HelpRequest, 0U);
  expectCommand(query_test, 'r', DacCommandKind::ReadbackRequest, 0U);

  const char* line_test = "CR and LF are ignored explicitly";
  expectCommand(line_test, '\r', DacCommandKind::IgnoredLineEnding, 0U);
  expectCommand(line_test, '\n', DacCommandKind::IgnoredLineEnding, 0U);

  const char* malformed_test = "all other sampled bytes are rejected";
  expectCommand(malformed_test, '5', DacCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 'S', DacCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 'R', DacCommandKind::Rejected, 0U);
  expectCommand(malformed_test, ' ', DacCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 0U, DacCommandKind::Rejected, 0U);
  expectCommand(malformed_test, 0xFFU, DacCommandKind::Rejected, 0U);
}

void testCommandDecoderExhaustivelyClassifiesAllBytes() {
  const char* test = "every byte has the documented DAC classification";
  for (std::uint32_t value = 0U; value <= 0xFFU; ++value) {
    const std::uint8_t byte = static_cast<std::uint8_t>(value);
    const DacCommand command = decodeDacCommand(byte);
    const bool is_level = byte >= '0' && byte <= '4';
    const bool is_status = byte == 's';
    const bool is_help = byte == '?';
    const bool is_readback = byte == 'r';
    const bool is_line_ending = byte == '\r' || byte == '\n';

    if (is_level) {
      CHECK(test, command.kind == DacCommandKind::LevelRequest);
      CHECK(test, command.requested_permille ==
                      static_cast<std::uint32_t>(byte - '0') * 250U);
    } else if (is_status) {
      CHECK(test, command.kind == DacCommandKind::StatusRequest);
    } else if (is_help) {
      CHECK(test, command.kind == DacCommandKind::HelpRequest);
    } else if (is_readback) {
      CHECK(test, command.kind == DacCommandKind::ReadbackRequest);
    } else if (is_line_ending) {
      CHECK(test, command.kind == DacCommandKind::IgnoredLineEnding);
    } else {
      CHECK(test, command.kind == DacCommandKind::Rejected);
    }
  }
}

void testSharedControllerOwnsCommitAndFaultPolicy() {
  const char* applied_test = "valid DAC intent returns one write action";
  auto model = makeOutputController(MAXIMUM_12_BIT_CODE);
  const auto applied = requestOutputPermille(model, 750U);
  CHECK(applied_test,
        applied.status == OutputControllerTransitionStatus::Applied);
  CHECK(applied_test, applied.action == OutputControllerAction::WriteCode);
  CHECK(applied_test, applied.code == 3071U);
  CHECK(applied_test, applied.model.applied_request_count == 1U);

  const char* rejected_test = "malformed byte preserves DAC output intent";
  const auto rejected = recordRejectedOutputByte(applied.model);
  CHECK(rejected_test, rejected.status ==
                           OutputControllerTransitionStatus::
                               RejectedByteRecorded);
  CHECK(rejected_test, rejected.action == OutputControllerAction::NoWrite);
  CHECK(rejected_test, rejected.model.applied_output_code == 3071U);
  CHECK(rejected_test, rejected.model.rejected_byte_count == 1U);

  const char* fault_test = "mapping failure forces defined zero and latches";
  const auto fault = requestOutputPermille(rejected.model, 1001U);
  CHECK(fault_test, fault.status ==
                        OutputControllerTransitionStatus::Faulted);
  CHECK(fault_test, fault.action == OutputControllerAction::ForceZero);
  CHECK(fault_test, fault.model.state == OutputControllerState::Fault);
  CHECK(fault_test,
        fault.model.fault == OutputControllerFault::MappingFailure);
  CHECK(fault_test, fault.model.mapping_status ==
                        OutputMappingStatus::PermilleOutOfRange);
  CHECK(fault_test, fault.model.applied_output_code == 0U);

  const auto ignored = requestOutputPermille(fault.model, 500U);
  CHECK(fault_test, ignored.status ==
                        OutputControllerTransitionStatus::IgnoredWhileFaulted);
  CHECK(fault_test, ignored.action == OutputControllerAction::NoWrite);
  CHECK(fault_test, ignored.model.fault == fault.model.fault);
}

void testControllerDefendsCorruptionAndSaturatesDiagnostics() {
  const char* corrupt_test = "corrupt controller model forces defined zero";
  auto corrupt = makeOutputController(MAXIMUM_12_BIT_CODE);
  corrupt.state = static_cast<OutputControllerState>(99);
  const auto fault = requestOutputPermille(corrupt, 500U);
  CHECK(corrupt_test,
        fault.model.fault == OutputControllerFault::InvalidState);
  CHECK(corrupt_test, fault.action == OutputControllerAction::ForceZero);

  auto inconsistent = makeOutputController(MAXIMUM_12_BIT_CODE);
  inconsistent.last_requested_permille = 750U;
  inconsistent.applied_output_code = 2048U;
  const auto rejection_fault = recordRejectedOutputByte(inconsistent);
  CHECK(corrupt_test,
        rejection_fault.model.fault == OutputControllerFault::InvalidState);
  CHECK(corrupt_test,
        rejection_fault.action == OutputControllerAction::ForceZero);

  const char* construction_test = "zero maximum faults construction";
  const auto invalid = makeOutputController(0U);
  CHECK(construction_test, invalid.state == OutputControllerState::Fault);
  CHECK(construction_test,
        invalid.mapping_status == OutputMappingStatus::InvalidMaximum);

  const char* saturation_test = "controller counters saturate";
  auto saturated = makeOutputController(MAXIMUM_12_BIT_CODE);
  saturated.applied_request_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto applied = requestOutputPermille(saturated, 500U);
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

void testPureFunctionsDoNotDependOnDiagnosticCounters() {
  const char* test = "pure decisions are independent of command counters";
  const OutputMappingResult before =
      mapPermilleToOutputCode(500U, MAXIMUM_12_BIT_CODE);

  std::uint32_t simulated_rejected_count = 0U;
  std::uint32_t simulated_readback_count = 0U;
  const std::uint8_t bytes[] = {'x', 'r', '9', 'r', 'S', 0xFFU};
  for (const std::uint8_t byte : bytes) {
    const DacCommandKind kind = decodeDacCommand(byte).kind;
    if (kind == DacCommandKind::Rejected) {
      ++simulated_rejected_count;
    } else if (kind == DacCommandKind::ReadbackRequest) {
      ++simulated_readback_count;
    }
  }

  const OutputMappingResult after =
      mapPermilleToOutputCode(500U, MAXIMUM_12_BIT_CODE);
  CHECK(test, simulated_rejected_count == 4U);
  CHECK(test, simulated_readback_count == 2U);
  CHECK(test, before.status == OutputMappingStatus::Ok);
  CHECK(test, after.status == before.status);
  CHECK(test, after.code == before.code);
  expectCommand(test, '2', DacCommandKind::LevelRequest, 500U);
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
  testSharedControllerOwnsCommitAndFaultPolicy();
  testControllerDefendsCorruptionAndSaturatesDiagnostics();
  testPureFunctionsDoNotDependOnDiagnosticCounters();
  testMaximumUint32IsOverflowSafe();

  if (failure_count != 0) {
    std::cerr << failure_count << " DAC-output test(s) failed\n";
    return 1;
  }

  std::cout << "All Lesson 14 DAC-output tests passed\n";
  return 0;
}

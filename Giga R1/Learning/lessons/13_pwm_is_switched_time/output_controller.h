#ifndef GIGA_LEARNING_OUTPUT_CONTROLLER_H
#define GIGA_LEARNING_OUTPUT_CONTROLLER_H

#include <cstdint>

#include "output_mapping.h"

namespace giga_learning {

enum class OutputControllerState : std::uint8_t {
  Ready,
  Fault
};

enum class OutputControllerFault : std::uint8_t {
  None,
  InvalidState,
  MappingFailure
};

struct OutputControllerModel {
  OutputControllerState state;
  OutputControllerFault fault;
  OutputMappingStatus mapping_status;
  std::uint32_t maximum_code;
  std::uint32_t last_requested_permille;
  std::uint32_t applied_output_code;
  std::uint32_t applied_request_count;
  std::uint32_t rejected_byte_count;
};

enum class OutputControllerTransitionStatus : std::uint8_t {
  Applied,
  RejectedByteRecorded,
  IgnoredWhileFaulted,
  Faulted
};

enum class OutputControllerAction : std::uint8_t {
  NoWrite,
  WriteCode,
  ForceZero
};

struct OutputControllerTransition {
  OutputControllerModel model;
  OutputControllerTransitionStatus status;
  OutputControllerAction action;
  std::uint32_t code;
};

OutputControllerModel makeOutputController(std::uint32_t maximum_code);

OutputControllerTransition requestOutputPermille(
    const OutputControllerModel& current,
    std::uint32_t requested_permille);

// Record one byte already classified as malformed by a protocol decoder.
// The saturating diagnostic is independent of the last valid output request.
OutputControllerTransition recordRejectedOutputByte(
    const OutputControllerModel& current);

const char* outputControllerFaultName(OutputControllerFault fault);
const char* outputControllerTransitionStatusName(
    OutputControllerTransitionStatus status);
const char* outputControllerActionName(OutputControllerAction action);

}  // namespace giga_learning

#endif

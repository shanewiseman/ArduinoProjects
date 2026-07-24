#include "output_controller.h"

#include <limits>

namespace giga_learning {
namespace {

void incrementSaturating(std::uint32_t& counter) {
  if (counter != std::numeric_limits<std::uint32_t>::max()) {
    ++counter;
  }
}

bool coherentReadyModel(const OutputControllerModel& model) {
  if (model.state != OutputControllerState::Ready ||
      model.fault != OutputControllerFault::None ||
      model.mapping_status != OutputMappingStatus::Ok ||
      model.maximum_code == 0U ||
      model.last_requested_permille > PERMILLE_FULL_SCALE ||
      model.applied_output_code > model.maximum_code) {
    return false;
  }
  const OutputMappingResult expected = mapPermilleToOutputCode(
      model.last_requested_permille, model.maximum_code);
  return expected.status == OutputMappingStatus::Ok &&
         expected.code == model.applied_output_code;
}

bool coherentFaultModel(const OutputControllerModel& model) {
  if (model.state != OutputControllerState::Fault ||
      model.last_requested_permille != 0U ||
      model.applied_output_code != 0U) {
    return false;
  }
  if (model.fault == OutputControllerFault::MappingFailure) {
    if (model.mapping_status == OutputMappingStatus::InvalidMaximum) {
      return model.maximum_code == 0U;
    }
    if (model.mapping_status == OutputMappingStatus::PermilleOutOfRange) {
      return model.maximum_code > 0U;
    }
    return false;
  }
  return model.fault == OutputControllerFault::InvalidState &&
         model.mapping_status == OutputMappingStatus::Ok;
}

OutputControllerModel latchFault(const OutputControllerModel& current,
                                 OutputControllerFault fault,
                                 OutputMappingStatus mapping_status) {
  OutputControllerModel next = current;
  next.state = OutputControllerState::Fault;
  if (!coherentFaultModel(current)) {
    next.fault = fault;
    next.mapping_status = mapping_status;
  }
  next.last_requested_permille = 0U;
  next.applied_output_code = 0U;
  return next;
}

OutputControllerTransition faultTransition(
    const OutputControllerModel& current,
    OutputControllerFault fault,
    OutputMappingStatus mapping_status) {
  const OutputControllerModel model =
      latchFault(current, fault, mapping_status);
  return OutputControllerTransition{
      model,
      OutputControllerTransitionStatus::Faulted,
      OutputControllerAction::ForceZero,
      0U};
}

}  // namespace

OutputControllerModel makeOutputController(std::uint32_t maximum_code) {
  if (maximum_code == 0U) {
    return OutputControllerModel{
        OutputControllerState::Fault,
        OutputControllerFault::MappingFailure,
        OutputMappingStatus::InvalidMaximum,
        maximum_code,
        0U,
        0U,
        0U,
        0U};
  }
  return OutputControllerModel{
      OutputControllerState::Ready,
      OutputControllerFault::None,
      OutputMappingStatus::Ok,
      maximum_code,
      0U,
      0U,
      0U,
      0U};
}

OutputControllerTransition requestOutputPermille(
    const OutputControllerModel& current,
    std::uint32_t requested_permille) {
  if (coherentFaultModel(current)) {
    return OutputControllerTransition{
        current,
        OutputControllerTransitionStatus::IgnoredWhileFaulted,
        OutputControllerAction::NoWrite,
        0U};
  }
  if (!coherentReadyModel(current)) {
    return faultTransition(
        current,
        OutputControllerFault::InvalidState,
        OutputMappingStatus::Ok);
  }

  const OutputMappingResult mapping = mapPermilleToOutputCode(
      requested_permille, current.maximum_code);
  if (mapping.status != OutputMappingStatus::Ok) {
    return faultTransition(
        current,
        OutputControllerFault::MappingFailure,
        mapping.status);
  }

  OutputControllerModel next = current;
  next.last_requested_permille = requested_permille;
  next.applied_output_code = mapping.code;
  incrementSaturating(next.applied_request_count);
  return OutputControllerTransition{
      next,
      OutputControllerTransitionStatus::Applied,
      OutputControllerAction::WriteCode,
      mapping.code};
}

OutputControllerTransition recordRejectedOutputByte(
    const OutputControllerModel& current) {
  if (!coherentReadyModel(current) && !coherentFaultModel(current)) {
    return faultTransition(
        current,
        OutputControllerFault::InvalidState,
        OutputMappingStatus::Ok);
  }

  OutputControllerModel next = current;
  incrementSaturating(next.rejected_byte_count);
  return OutputControllerTransition{
      next,
      OutputControllerTransitionStatus::RejectedByteRecorded,
      OutputControllerAction::NoWrite,
      next.applied_output_code};
}

const char* outputControllerFaultName(OutputControllerFault fault) {
  switch (fault) {
    case OutputControllerFault::None:
      return "NONE";
    case OutputControllerFault::InvalidState:
      return "INVALID_STATE";
    case OutputControllerFault::MappingFailure:
      return "MAPPING_FAILURE";
  }
  return "UNKNOWN_FAULT";
}

const char* outputControllerTransitionStatusName(
    OutputControllerTransitionStatus status) {
  switch (status) {
    case OutputControllerTransitionStatus::Applied:
      return "APPLIED";
    case OutputControllerTransitionStatus::RejectedByteRecorded:
      return "REJECTED_BYTE_RECORDED";
    case OutputControllerTransitionStatus::IgnoredWhileFaulted:
      return "IGNORED_WHILE_FAULTED";
    case OutputControllerTransitionStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

const char* outputControllerActionName(OutputControllerAction action) {
  switch (action) {
    case OutputControllerAction::NoWrite:
      return "NO_WRITE";
    case OutputControllerAction::WriteCode:
      return "WRITE_CODE";
    case OutputControllerAction::ForceZero:
      return "FORCE_ZERO";
  }
  return "UNKNOWN_ACTION";
}

}  // namespace giga_learning

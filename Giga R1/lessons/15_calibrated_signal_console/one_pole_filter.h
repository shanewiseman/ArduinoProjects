#ifndef GIGA_LEARNING_ONE_POLE_FILTER_H
#define GIGA_LEARNING_ONE_POLE_FILTER_H

#include <cstdint>

namespace giga_learning {

enum class OnePoleFilterState : std::uint8_t {
  Ready,
  Fault
};

enum class OnePoleFilterFault : std::uint8_t {
  None,
  InvalidCoefficient,
  InvalidState,
  NumericalFailure
};

struct OnePoleFilterModel {
  // Valid models pair Ready with None or Fault with a named non-None fault.
  // The stored estimate is finite in both initialized and uninitialized models.
  OnePoleFilterState state;
  OnePoleFilterFault fault;
  double alpha;
  bool initialized;
  double estimate;
  std::uint32_t accepted_sample_count;
  std::uint32_t rejected_sample_count;
};

enum class OnePoleFilterStepStatus : std::uint8_t {
  Accepted,
  InputRejected,
  Faulted
};

struct OnePoleFilterStep {
  OnePoleFilterModel model;
  OnePoleFilterStepStatus status;
  bool has_output;
  double output;
};

OnePoleFilterModel makeOnePoleFilter(double alpha);

OnePoleFilterStep updateOnePoleFilter(
    const OnePoleFilterModel& current,
    double input);

// Reset dynamic history and diagnostics only for a fully valid Ready model.
// A faulted or corrupt model stays faulted; construct a new validated model
// to recover deliberately.
OnePoleFilterModel resetOnePoleFilter(const OnePoleFilterModel& current);

const char* onePoleFilterFaultName(OnePoleFilterFault fault);
const char* onePoleFilterStepStatusName(OnePoleFilterStepStatus status);

}  // namespace giga_learning

#endif

#include "one_pole_filter.h"

#include <cmath>

namespace giga_learning {
namespace {

bool validAlpha(double alpha) {
  return std::isfinite(alpha) && alpha > 0.0 && alpha <= 1.0;
}

bool isNamedFault(OnePoleFilterFault fault) {
  switch (fault) {
    case OnePoleFilterFault::InvalidCoefficient:
    case OnePoleFilterFault::InvalidState:
    case OnePoleFilterFault::NumericalFailure:
      return true;
    case OnePoleFilterFault::None:
      return false;
  }
  return false;
}

OnePoleFilterModel latchFault(const OnePoleFilterModel& current,
                              OnePoleFilterFault discovered_fault) {
  OnePoleFilterModel next = current;
  next.state = OnePoleFilterState::Fault;
  next.fault = isNamedFault(current.fault)
                   ? current.fault
                   : discovered_fault;
  return next;
}

OnePoleFilterStep faultStep(const OnePoleFilterModel& model) {
  return OnePoleFilterStep{
      model, OnePoleFilterStepStatus::Faulted, false, 0.0};
}

}  // namespace

OnePoleFilterModel makeOnePoleFilter(double alpha) {
  const bool valid = validAlpha(alpha);
  return OnePoleFilterModel{
      valid ? OnePoleFilterState::Ready : OnePoleFilterState::Fault,
      valid ? OnePoleFilterFault::None
            : OnePoleFilterFault::InvalidCoefficient,
      alpha,
      false,
      0.0,
      0,
      0};
}

OnePoleFilterStep updateOnePoleFilter(
    const OnePoleFilterModel& current,
    double input) {
  if (current.state == OnePoleFilterState::Fault) {
    return faultStep(
        latchFault(current, OnePoleFilterFault::InvalidState));
  }
  if (current.state != OnePoleFilterState::Ready ||
      current.fault != OnePoleFilterFault::None) {
    return faultStep(
        latchFault(current, OnePoleFilterFault::InvalidState));
  }
  if (!validAlpha(current.alpha)) {
    return faultStep(
        latchFault(current, OnePoleFilterFault::InvalidCoefficient));
  }
  if (!std::isfinite(current.estimate)) {
    return faultStep(
        latchFault(current, OnePoleFilterFault::NumericalFailure));
  }

  if (!std::isfinite(input)) {
    OnePoleFilterModel rejected = current;
    ++rejected.rejected_sample_count;
    return OnePoleFilterStep{
        rejected,
        OnePoleFilterStepStatus::InputRejected,
        current.initialized,
        current.initialized ? current.estimate : 0.0};
  }

  OnePoleFilterModel next = current;
  double next_estimate = input;
  if (current.initialized) {
    next_estimate =
        (1.0 - current.alpha) * current.estimate +
        current.alpha * input;
  }
  if (!std::isfinite(next_estimate)) {
    return faultStep(
        latchFault(current, OnePoleFilterFault::NumericalFailure));
  }

  next.initialized = true;
  next.estimate = next_estimate;
  ++next.accepted_sample_count;
  return OnePoleFilterStep{
      next, OnePoleFilterStepStatus::Accepted, true, next_estimate};
}

OnePoleFilterModel resetOnePoleFilter(const OnePoleFilterModel& current) {
  if (current.state == OnePoleFilterState::Fault) {
    return latchFault(current, OnePoleFilterFault::InvalidState);
  }
  if (current.state != OnePoleFilterState::Ready ||
      current.fault != OnePoleFilterFault::None) {
    return latchFault(current, OnePoleFilterFault::InvalidState);
  }
  if (!validAlpha(current.alpha)) {
    return latchFault(
        current, OnePoleFilterFault::InvalidCoefficient);
  }
  if (!std::isfinite(current.estimate)) {
    return latchFault(current, OnePoleFilterFault::NumericalFailure);
  }
  return makeOnePoleFilter(current.alpha);
}

const char* onePoleFilterFaultName(OnePoleFilterFault fault) {
  switch (fault) {
    case OnePoleFilterFault::None:
      return "NONE";
    case OnePoleFilterFault::InvalidCoefficient:
      return "INVALID_COEFFICIENT";
    case OnePoleFilterFault::InvalidState:
      return "INVALID_STATE";
    case OnePoleFilterFault::NumericalFailure:
      return "NUMERICAL_FAILURE";
  }
  return "UNKNOWN_FAULT";
}

const char* onePoleFilterStepStatusName(OnePoleFilterStepStatus status) {
  switch (status) {
    case OnePoleFilterStepStatus::Accepted:
      return "ACCEPTED";
    case OnePoleFilterStepStatus::InputRejected:
      return "INPUT_REJECTED";
    case OnePoleFilterStepStatus::Faulted:
      return "FAULTED";
  }
  return "UNKNOWN_STATUS";
}

}  // namespace giga_learning

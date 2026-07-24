#include "sample_schedule.h"

namespace giga_learning {
namespace {

SampleScheduleModel makeFaultedModel(const SampleScheduleModel& current,
                                     SampleScheduleFault fault) {
  SampleScheduleModel faulted = current;
  faulted.state = SampleScheduleState::Fault;
  faulted.fault = fault;
  return faulted;
}

bool isValidPeriod(std::uint32_t period_us) {
  return period_us > 0 && period_us <= MAX_UNAMBIGUOUS_PERIOD_US;
}

bool isRealFault(SampleScheduleFault fault) {
  switch (fault) {
    case SampleScheduleFault::InvalidPeriod:
    case SampleScheduleFault::InvalidState:
      return true;
    case SampleScheduleFault::None:
      return false;
  }
  return false;
}

// With the documented half-range precondition, a modular difference in the
// lower half of uint32_t means now is at or after the deadline.
bool deadlineReached(std::uint32_t now_us, std::uint32_t deadline_us) {
  return (now_us - deadline_us) < 0x80000000u;
}

SampleScheduleDecision makeNoSampleDecision(
    const SampleScheduleModel& model) {
  return SampleScheduleDecision{model, false, 0, 0, 0};
}

}  // namespace

SampleScheduleModel makeSampleSchedule(std::uint32_t now_us,
                                       std::uint32_t period_us) {
  const bool valid_period = isValidPeriod(period_us);
  return SampleScheduleModel{
      valid_period ? SampleScheduleState::Waiting
                   : SampleScheduleState::Fault,
      valid_period ? SampleScheduleFault::None
                   : SampleScheduleFault::InvalidPeriod,
      period_us,
      now_us + period_us,
      0,
      0};
}

SampleScheduleDecision serviceSampleSchedule(
    const SampleScheduleModel& current,
    std::uint32_t now_us) {
  if (current.state == SampleScheduleState::Fault) {
    if (!isRealFault(current.fault)) {
      return makeNoSampleDecision(
          makeFaultedModel(current, SampleScheduleFault::InvalidState));
    }
    return makeNoSampleDecision(current);
  }

  if (current.state != SampleScheduleState::Waiting) {
    return makeNoSampleDecision(
        makeFaultedModel(current, SampleScheduleFault::InvalidState));
  }

  if (current.fault != SampleScheduleFault::None) {
    return makeNoSampleDecision(
        makeFaultedModel(current, SampleScheduleFault::InvalidState));
  }

  if (!isValidPeriod(current.period_us)) {
    return makeNoSampleDecision(
        makeFaultedModel(current, SampleScheduleFault::InvalidPeriod));
  }

  if (!deadlineReached(now_us, current.next_due_us)) {
    return makeNoSampleDecision(current);
  }

  const std::uint32_t elapsed_from_oldest_due_us =
      now_us - current.next_due_us;
  const std::uint32_t missed_slot_count =
      elapsed_from_oldest_due_us / current.period_us;
  const std::uint32_t scheduled_at_us =
      current.next_due_us + missed_slot_count * current.period_us;

  SampleScheduleModel next = current;
  next.next_due_us = scheduled_at_us + current.period_us;
  ++next.sample_count;
  next.total_missed_slot_count += missed_slot_count;

  return SampleScheduleDecision{
      next,
      true,
      scheduled_at_us,
      now_us - scheduled_at_us,
      missed_slot_count};
}

const char* sampleScheduleFaultName(SampleScheduleFault fault) {
  switch (fault) {
    case SampleScheduleFault::None:
      return "NONE";
    case SampleScheduleFault::InvalidPeriod:
      return "INVALID_PERIOD";
    case SampleScheduleFault::InvalidState:
      return "INVALID_STATE";
  }
  return "UNKNOWN_FAULT";
}

}  // namespace giga_learning

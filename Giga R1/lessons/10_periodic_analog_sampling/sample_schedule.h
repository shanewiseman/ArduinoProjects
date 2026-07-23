#ifndef GIGA_LEARNING_SAMPLE_SCHEDULE_H
#define GIGA_LEARNING_SAMPLE_SCHEDULE_H

#include <cstdint>

namespace giga_learning {

constexpr std::uint32_t MAX_UNAMBIGUOUS_PERIOD_US = 0x7fffffffu;

enum class SampleScheduleState : std::uint8_t {
  Waiting,
  Fault
};

enum class SampleScheduleFault : std::uint8_t {
  None,
  InvalidPeriod,
  InvalidState
};

struct SampleScheduleModel {
  // Coherent models have exactly one of two pairings: Waiting/None or
  // Fault/a named non-None fault. Service normalizes corrupt pairings to
  // Fault/InvalidState before it can request another acquisition.
  SampleScheduleState state;
  SampleScheduleFault fault;
  std::uint32_t period_us;
  std::uint32_t next_due_us;
  std::uint32_t sample_count;
  std::uint32_t total_missed_slot_count;
};

struct SampleScheduleDecision {
  SampleScheduleModel model;
  bool sample_due;
  std::uint32_t scheduled_at_us;
  std::uint32_t lateness_us;
  std::uint32_t missed_slot_count;
};

SampleScheduleModel makeSampleSchedule(std::uint32_t now_us,
                                       std::uint32_t period_us);

SampleScheduleDecision serviceSampleSchedule(
    const SampleScheduleModel& current,
    std::uint32_t now_us);

const char* sampleScheduleFaultName(SampleScheduleFault fault);

}  // namespace giga_learning

#endif

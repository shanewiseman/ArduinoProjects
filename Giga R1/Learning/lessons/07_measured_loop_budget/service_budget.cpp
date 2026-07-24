#include "service_budget.h"

namespace giga_learning {
namespace {

std::uint32_t elapsed(std::uint32_t now_us,
                      std::uint32_t since_us) noexcept {
  return static_cast<std::uint32_t>(now_us - since_us);
}

}  // namespace

ServiceStats makeServiceStats() noexcept {
  ServiceStats stats{};
  stats.has_previous_start = false;
  stats.previous_start_us = 0;
  stats.observation_count = 0;
  stats.gap_observation_count = 0;
  stats.max_observed_start_gap_us = 0;
  stats.max_observed_required_work_us = 0;
  stats.start_gap_miss_count = 0;
  stats.required_work_miss_count = 0;
  return stats;
}

ServiceObservation observeService(
    const ServiceStats& current,
    std::uint32_t service_start_us,
    std::uint32_t required_work_finished_us,
    const ServiceBudget& budget) noexcept {
  ServiceObservation observation{};
  observation.next = current;
  observation.gap_available = current.has_previous_start;
  observation.start_gap_us = 0;
  observation.required_work_us =
      elapsed(required_work_finished_us, service_start_us);
  observation.start_gap_missed = false;
  observation.required_work_missed =
      observation.required_work_us > budget.max_required_work_us;

  ++observation.next.observation_count;
  if (observation.required_work_us >
      observation.next.max_observed_required_work_us) {
    observation.next.max_observed_required_work_us =
        observation.required_work_us;
  }
  if (observation.required_work_missed) {
    ++observation.next.required_work_miss_count;
  }

  if (observation.gap_available) {
    observation.start_gap_us =
        elapsed(service_start_us, current.previous_start_us);
    observation.start_gap_missed =
        observation.start_gap_us > budget.max_start_gap_us;
    ++observation.next.gap_observation_count;

    if (observation.start_gap_us >
        observation.next.max_observed_start_gap_us) {
      observation.next.max_observed_start_gap_us =
          observation.start_gap_us;
    }
    if (observation.start_gap_missed) {
      ++observation.next.start_gap_miss_count;
    }
  }

  observation.next.has_previous_start = true;
  observation.next.previous_start_us = service_start_us;
  return observation;
}

ServiceStats beginNextServiceWindow(const ServiceStats& current) noexcept {
  ServiceStats next = current;
  next.observation_count = 0;
  next.gap_observation_count = 0;
  next.max_observed_start_gap_us = 0;
  next.max_observed_required_work_us = 0;
  next.start_gap_miss_count = 0;
  next.required_work_miss_count = 0;
  return next;
}

LatenessStats makeLatenessStats() noexcept {
  LatenessStats stats{};
  stats.observation_count = 0;
  stats.max_observed_lateness_ms = 0;
  stats.miss_count = 0;
  return stats;
}

LatenessObservation observeLateness(
    const LatenessStats& current,
    std::uint32_t lateness_ms,
    std::uint32_t max_allowed_lateness_ms) noexcept {
  LatenessObservation observation{};
  observation.next = current;
  observation.missed = lateness_ms > max_allowed_lateness_ms;

  ++observation.next.observation_count;
  if (lateness_ms > observation.next.max_observed_lateness_ms) {
    observation.next.max_observed_lateness_ms = lateness_ms;
  }
  if (observation.missed) {
    ++observation.next.miss_count;
  }

  return observation;
}

LatenessStats beginNextLatenessWindow(
    const LatenessStats& current) noexcept {
  LatenessStats next = current;
  next.observation_count = 0;
  next.max_observed_lateness_ms = 0;
  next.miss_count = 0;
  return next;
}

}  // namespace giga_learning

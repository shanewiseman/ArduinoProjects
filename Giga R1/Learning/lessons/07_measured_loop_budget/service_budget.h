#ifndef GIGA_LEARNING_SERVICE_BUDGET_H
#define GIGA_LEARNING_SERVICE_BUDGET_H

#include <cstdint>

namespace giga_learning {

struct ServiceBudget {
  std::uint32_t max_start_gap_us;
  std::uint32_t max_required_work_us;
};

struct ServiceStats {
  bool has_previous_start;
  std::uint32_t previous_start_us;
  std::uint32_t observation_count;
  std::uint32_t gap_observation_count;
  std::uint32_t max_observed_start_gap_us;
  std::uint32_t max_observed_required_work_us;
  std::uint32_t start_gap_miss_count;
  std::uint32_t required_work_miss_count;
};

struct ServiceObservation {
  ServiceStats next;
  bool gap_available;
  std::uint32_t start_gap_us;
  std::uint32_t required_work_us;
  bool start_gap_missed;
  bool required_work_missed;
};

struct LatenessStats {
  std::uint32_t observation_count;
  std::uint32_t max_observed_lateness_ms;
  std::uint32_t miss_count;
};

struct LatenessObservation {
  LatenessStats next;
  bool missed;
};

ServiceStats makeServiceStats() noexcept;

// Timestamps are low 32-bit microsecond values that advance monotonically
// modulo 2^32. Start and finish belong to the same service pass, and neither
// measured interval may contain a complete unobserved wrap.
ServiceObservation observeService(
    const ServiceStats& current,
    std::uint32_t service_start_us,
    std::uint32_t required_work_finished_us,
    const ServiceBudget& budget) noexcept;

// Clear one reporting window while retaining the previous service point. The
// next observation therefore includes time spent formatting/printing a report.
ServiceStats beginNextServiceWindow(const ServiceStats& current) noexcept;

LatenessStats makeLatenessStats() noexcept;

LatenessObservation observeLateness(
    const LatenessStats& current,
    std::uint32_t lateness_ms,
    std::uint32_t max_allowed_lateness_ms) noexcept;

LatenessStats beginNextLatenessWindow(
    const LatenessStats& current) noexcept;

}  // namespace giga_learning

#endif

#ifndef GIGA_LEARNING_TRAFFIC_CONTROLLER_H
#define GIGA_LEARNING_TRAFFIC_CONTROLLER_H

#include <cstdint>

namespace giga_learning {

enum class TrafficState : std::uint8_t {
  VehiclesGo,
  VehiclesWarning,
  VehiclesStopped,
  Fault
};

enum class ControllerEvent : std::uint8_t {
  None,
  PedestrianRequest
};

enum class FaultReason : std::uint8_t {
  None,
  InvalidState,
  InvalidEvent
};

enum class TransitionReason : std::uint8_t {
  None,
  RequestAccepted,
  WarningElapsed,
  StopElapsed,
  FaultEntered
};

struct TrafficTiming {
  std::uint32_t warning_duration_ms;
  std::uint32_t stopped_duration_ms;
};

struct TrafficControllerModel {
  TrafficState state;
  std::uint32_t state_entered_at_ms;
  std::uint32_t accepted_request_count;
  std::uint32_t ignored_request_count;
  std::uint32_t completed_cycle_count;
  FaultReason fault_reason;
};

struct StepResult {
  TrafficControllerModel next;
  TransitionReason transition;
  bool request_ignored;
  std::uint32_t transition_lateness_ms;
};

struct RgbIntent {
  bool red_on;
  bool green_on;
  bool blue_on;
};

TrafficControllerModel makeInitialController(std::uint32_t now_ms) noexcept;

// `current` must originate from makeInitialController() or an earlier
// StepResult.next. State and event enum values are checked defensively; the
// remaining model fields are trusted as this controller's own prior output.
StepResult stepTrafficController(const TrafficControllerModel& current,
                                 ControllerEvent event,
                                 std::uint32_t now_ms,
                                 const TrafficTiming& timing) noexcept;

RgbIntent rgbIntentFor(TrafficState state) noexcept;

}  // namespace giga_learning

#endif

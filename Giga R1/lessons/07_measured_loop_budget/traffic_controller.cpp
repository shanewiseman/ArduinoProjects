#include "traffic_controller.h"

namespace giga_learning {
namespace {

std::uint32_t elapsed(std::uint32_t now_ms,
                      std::uint32_t since_ms) noexcept {
  return static_cast<std::uint32_t>(now_ms - since_ms);
}

bool isValidState(TrafficState state) noexcept {
  switch (state) {
    case TrafficState::VehiclesGo:
    case TrafficState::VehiclesWarning:
    case TrafficState::VehiclesStopped:
    case TrafficState::Fault:
      return true;
  }
  return false;
}

bool isValidEvent(ControllerEvent event) noexcept {
  switch (event) {
    case ControllerEvent::None:
    case ControllerEvent::PedestrianRequest:
      return true;
  }
  return false;
}

StepResult unchangedResult(const TrafficControllerModel& current) noexcept {
  StepResult result{};
  result.next = current;
  result.transition = TransitionReason::None;
  result.request_ignored = false;
  result.transition_lateness_ms = 0;
  return result;
}

void enterState(StepResult& result,
                TrafficState next_state,
                TransitionReason reason,
                std::uint32_t now_ms) noexcept {
  result.next.state = next_state;
  result.next.state_entered_at_ms = now_ms;
  result.transition = reason;
}

void enterFault(StepResult& result,
                FaultReason reason,
                std::uint32_t now_ms) noexcept {
  result.next.fault_reason = reason;
  enterState(result, TrafficState::Fault, TransitionReason::FaultEntered,
             now_ms);
}

}  // namespace

TrafficControllerModel makeInitialController(std::uint32_t now_ms) noexcept {
  TrafficControllerModel model{};
  model.state = TrafficState::VehiclesGo;
  model.state_entered_at_ms = now_ms;
  model.accepted_request_count = 0;
  model.ignored_request_count = 0;
  model.completed_cycle_count = 0;
  model.fault_reason = FaultReason::None;
  return model;
}

StepResult stepTrafficController(const TrafficControllerModel& current,
                                 ControllerEvent event,
                                 std::uint32_t now_ms,
                                 const TrafficTiming& timing) noexcept {
  StepResult result = unchangedResult(current);

  if (!isValidState(current.state)) {
    enterFault(result, FaultReason::InvalidState, now_ms);
    return result;
  }

  // Fault is latched. Preserve its original reason and count a valid request as
  // ignored, but do not allow time or input to leave the state.
  if (current.state == TrafficState::Fault) {
    if (event == ControllerEvent::PedestrianRequest) {
      ++result.next.ignored_request_count;
      result.request_ignored = true;
    }
    return result;
  }

  if (!isValidEvent(event)) {
    enterFault(result, FaultReason::InvalidEvent, now_ms);
    return result;
  }

  const bool request = event == ControllerEvent::PedestrianRequest;

  switch (current.state) {
    case TrafficState::VehiclesGo:
      if (request) {
        ++result.next.accepted_request_count;
        enterState(result, TrafficState::VehiclesWarning,
                   TransitionReason::RequestAccepted, now_ms);
      }
      break;

    case TrafficState::VehiclesWarning: {
      if (request) {
        ++result.next.ignored_request_count;
        result.request_ignored = true;
      }

      const std::uint32_t state_age_ms =
          elapsed(now_ms, current.state_entered_at_ms);
      if (state_age_ms >= timing.warning_duration_ms) {
        result.transition_lateness_ms =
            state_age_ms - timing.warning_duration_ms;
        enterState(result, TrafficState::VehiclesStopped,
                   TransitionReason::WarningElapsed, now_ms);
      }
      break;
    }

    case TrafficState::VehiclesStopped: {
      if (request) {
        ++result.next.ignored_request_count;
        result.request_ignored = true;
      }

      const std::uint32_t state_age_ms =
          elapsed(now_ms, current.state_entered_at_ms);
      if (state_age_ms >= timing.stopped_duration_ms) {
        result.transition_lateness_ms =
            state_age_ms - timing.stopped_duration_ms;
        ++result.next.completed_cycle_count;
        enterState(result, TrafficState::VehiclesGo,
                   TransitionReason::StopElapsed, now_ms);
      }
      break;
    }

    case TrafficState::Fault:
      // Handled before event validation so the original fault remains latched.
      break;
  }

  return result;
}

RgbIntent rgbIntentFor(TrafficState state) noexcept {
  switch (state) {
    case TrafficState::VehiclesGo:
      return RgbIntent{false, true, false};
    case TrafficState::VehiclesWarning:
      return RgbIntent{true, true, false};
    case TrafficState::VehiclesStopped:
      return RgbIntent{true, false, false};
    case TrafficState::Fault:
      return RgbIntent{true, false, true};
  }

  // An invalid state is made visible as the same magenta fault intent.
  return RgbIntent{true, false, true};
}

}  // namespace giga_learning

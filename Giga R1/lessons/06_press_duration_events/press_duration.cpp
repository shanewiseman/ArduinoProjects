#include "press_duration.h"

namespace giga_learning {
namespace {

std::uint32_t elapsed(std::uint32_t now_ms,
                      std::uint32_t since_ms) noexcept {
  return static_cast<std::uint32_t>(now_ms - since_ms);
}

bool isValidButtonState(ButtonState state) noexcept {
  switch (state) {
    case ButtonState::Released:
    case ButtonState::Pressed:
      return true;
  }
  return false;
}

bool isValidButtonEvent(ButtonEvent event) noexcept {
  switch (event) {
    case ButtonEvent::None:
    case ButtonEvent::Pressed:
    case ButtonEvent::Released:
      return true;
  }
  return false;
}

bool isValidSequenceState(PressSequenceState state) noexcept {
  switch (state) {
    case PressSequenceState::Ready:
    case PressSequenceState::TimingPress:
    case PressSequenceState::SuppressingBootHold:
    case PressSequenceState::Fault:
      return true;
  }
  return false;
}

PressDurationResult unchangedResult(
    const PressDurationModel& current) noexcept {
  PressDurationResult result{};
  result.next = current;
  result.transition = PressTransitionReason::None;
  result.gesture = PressGesture::None;
  result.gesture_duration_ms = 0;
  return result;
}

void enterFault(PressDurationResult& result,
                PressFaultReason reason) noexcept {
  result.next.state = PressSequenceState::Fault;
  result.next.fault_reason = reason;
  result.transition = PressTransitionReason::FaultEntered;
}

}  // namespace

PressDurationModel makeInitialPressDurationModel(
    ButtonState initial_button_state,
    std::uint32_t now_ms) noexcept {
  PressDurationModel model{};
  model.press_started_at_ms = now_ms;
  model.short_press_count = 0;
  model.long_press_count = 0;
  model.fault_reason = PressFaultReason::None;

  if (!isValidButtonState(initial_button_state)) {
    model.state = PressSequenceState::Fault;
    model.fault_reason = PressFaultReason::InvalidInitialButtonState;
  } else if (initial_button_state == ButtonState::Pressed) {
    model.state = PressSequenceState::SuppressingBootHold;
  } else {
    model.state = PressSequenceState::Ready;
  }

  return model;
}

PressDurationResult stepPressDuration(
    const PressDurationModel& current,
    ButtonEvent event,
    std::uint32_t now_ms,
    const PressDurationPolicy& policy) noexcept {
  PressDurationResult result = unchangedResult(current);

  if (!isValidSequenceState(current.state)) {
    enterFault(result, PressFaultReason::InvalidState);
    return result;
  }

  // Preserve the first fault. Event validity and later input cannot replace it.
  if (current.state == PressSequenceState::Fault) {
    return result;
  }

  if (!isValidButtonEvent(event)) {
    enterFault(result, PressFaultReason::InvalidEvent);
    return result;
  }

  switch (current.state) {
    case PressSequenceState::Ready:
      if (event == ButtonEvent::Pressed) {
        result.next.state = PressSequenceState::TimingPress;
        result.next.press_started_at_ms = now_ms;
        result.transition = PressTransitionReason::PressStarted;
      } else if (event == ButtonEvent::Released) {
        enterFault(result, PressFaultReason::UnexpectedReleased);
      }
      break;

    case PressSequenceState::TimingPress:
      if (event == ButtonEvent::Pressed) {
        enterFault(result, PressFaultReason::UnexpectedPressed);
      } else if (event == ButtonEvent::Released) {
        result.gesture_duration_ms =
            elapsed(now_ms, current.press_started_at_ms);
        result.next.state = PressSequenceState::Ready;
        result.transition = PressTransitionReason::GestureClassified;

        if (result.gesture_duration_ms >=
            policy.long_press_threshold_ms) {
          result.gesture = PressGesture::LongPress;
          ++result.next.long_press_count;
        } else {
          result.gesture = PressGesture::ShortPress;
          ++result.next.short_press_count;
        }
      }
      break;

    case PressSequenceState::SuppressingBootHold:
      if (event == ButtonEvent::Pressed) {
        enterFault(result, PressFaultReason::UnexpectedPressed);
      } else if (event == ButtonEvent::Released) {
        result.next.state = PressSequenceState::Ready;
        result.transition = PressTransitionReason::BootHoldReleased;
      }
      break;

    case PressSequenceState::Fault:
      // Handled above so the original fault remains latched.
      break;
  }

  return result;
}

PressRgbIntent pressRgbIntentFor(PressSequenceState state) noexcept {
  switch (state) {
    case PressSequenceState::Ready:
      return PressRgbIntent{false, true, false};
    case PressSequenceState::TimingPress:
      return PressRgbIntent{true, true, false};
    case PressSequenceState::SuppressingBootHold:
      return PressRgbIntent{true, false, false};
    case PressSequenceState::Fault:
      return PressRgbIntent{true, false, true};
  }

  return PressRgbIntent{true, false, true};
}

}  // namespace giga_learning

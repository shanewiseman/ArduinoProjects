#ifndef GIGA_LEARNING_PRESS_DURATION_H
#define GIGA_LEARNING_PRESS_DURATION_H

#include <cstdint>

#include "button_debouncer.h"

namespace giga_learning {

constexpr std::uint32_t TEACHING_LONG_PRESS_THRESHOLD_MS = 1000;

enum class PressSequenceState : std::uint8_t {
  Ready,
  TimingPress,
  SuppressingBootHold,
  Fault
};

enum class PressGesture : std::uint8_t {
  None,
  ShortPress,
  LongPress
};

enum class PressFaultReason : std::uint8_t {
  None,
  InvalidInitialButtonState,
  InvalidState,
  InvalidEvent,
  UnexpectedPressed,
  UnexpectedReleased
};

enum class PressTransitionReason : std::uint8_t {
  None,
  PressStarted,
  BootHoldReleased,
  GestureClassified,
  FaultEntered
};

struct PressDurationPolicy {
  std::uint32_t long_press_threshold_ms;
};

struct PressDurationModel {
  PressSequenceState state;
  std::uint32_t press_started_at_ms;
  std::uint32_t short_press_count;
  std::uint32_t long_press_count;
  PressFaultReason fault_reason;
};

struct PressDurationResult {
  PressDurationModel next;
  PressTransitionReason transition;
  PressGesture gesture;
  std::uint32_t gesture_duration_ms;
};

struct PressRgbIntent {
  bool red_on;
  bool green_on;
  bool blue_on;
};

// A button already held at initialization is suppressed until its debounced
// release. An invalid initial enum value creates a latched fault model.
PressDurationModel makeInitialPressDurationModel(
    ButtonState initial_button_state,
    std::uint32_t now_ms) noexcept;

// `current` must originate from makeInitialPressDurationModel() or an earlier
// result.next. Timestamps advance monotonically modulo 2^32 without a complete
// unobserved wrap. Keep `policy` unchanged for a complete Pressed/Released pair.
// The function classifies only when Released ends a timed press.
PressDurationResult stepPressDuration(
    const PressDurationModel& current,
    ButtonEvent event,
    std::uint32_t now_ms,
    const PressDurationPolicy& policy) noexcept;

PressRgbIntent pressRgbIntentFor(PressSequenceState state) noexcept;

}  // namespace giga_learning

#endif

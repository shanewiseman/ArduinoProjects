#ifndef GIGA_LEARNING_BUTTON_DEBOUNCER_H
#define GIGA_LEARNING_BUTTON_DEBOUNCER_H

#include <cstdint>

namespace giga_learning {

enum class ButtonState : std::uint8_t {
  Released,
  Pressed
};

enum class ButtonEvent : std::uint8_t {
  None,
  Pressed,
  Released
};

class ButtonDebouncer final {
 public:
  explicit constexpr ButtonDebouncer(
      std::uint32_t stable_interval_ms) noexcept
      : stable_interval_ms_(stable_interval_ms),
        stable_state_(ButtonState::Released),
        candidate_state_(ButtonState::Released),
        candidate_since_ms_(0),
        initialized_(false) {}

  // Establish startup policy explicitly and cancel any pending transition.
  // reset() never emits an event. initial_state must be a declared enum value.
  void reset(ButtonState initial_state, std::uint32_t now_ms) noexcept {
    stable_state_ = initial_state;
    candidate_state_ = initial_state;
    candidate_since_ms_ = now_ms;
    initialized_ = true;
  }

  // observed_state must be a declared enum value, and timestamps must advance
  // monotonically modulo 2^32 without a complete unobserved wrap.
  ButtonEvent update(ButtonState observed_state,
                     std::uint32_t now_ms) noexcept {
    // Pre-reset calls remain inert rather than silently choosing boot policy.
    if (!initialized_) {
      return ButtonEvent::None;
    }

    if (observed_state != candidate_state_) {
      candidate_state_ = observed_state;
      candidate_since_ms_ = now_ms;
    }

    if (candidate_state_ == stable_state_) {
      return ButtonEvent::None;
    }

    if (elapsed(now_ms, candidate_since_ms_) < stable_interval_ms_) {
      return ButtonEvent::None;
    }

    stable_state_ = candidate_state_;
    return stable_state_ == ButtonState::Pressed
               ? ButtonEvent::Pressed
               : ButtonEvent::Released;
  }

  constexpr bool isInitialized() const noexcept {
    return initialized_;
  }

  // Precondition: isInitialized() is true.
  constexpr ButtonState stableState() const noexcept {
    return stable_state_;
  }

  constexpr std::uint32_t stableIntervalMs() const noexcept {
    return stable_interval_ms_;
  }

 private:
  static std::uint32_t elapsed(std::uint32_t now_ms,
                               std::uint32_t since_ms) noexcept {
    return static_cast<std::uint32_t>(now_ms - since_ms);
  }

  std::uint32_t stable_interval_ms_;
  ButtonState stable_state_;
  ButtonState candidate_state_;
  std::uint32_t candidate_since_ms_;
  bool initialized_;
};

}  // namespace giga_learning

#endif

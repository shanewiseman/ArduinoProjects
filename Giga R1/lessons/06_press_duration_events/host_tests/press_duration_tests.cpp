#include "../button_debouncer.h"
#include "../press_duration.h"

#include <cstdint>
#include <iostream>
#include <limits>

using giga_learning::ButtonDebouncer;
using giga_learning::ButtonEvent;
using giga_learning::ButtonState;
using giga_learning::PressDurationModel;
using giga_learning::PressDurationPolicy;
using giga_learning::PressDurationResult;
using giga_learning::PressFaultReason;
using giga_learning::PressGesture;
using giga_learning::PressRgbIntent;
using giga_learning::PressSequenceState;
using giga_learning::PressTransitionReason;
using giga_learning::TEACHING_LONG_PRESS_THRESHOLD_MS;
using giga_learning::makeInitialPressDurationModel;
using giga_learning::pressRgbIntentFor;
using giga_learning::stepPressDuration;

namespace {

constexpr PressDurationPolicy STANDARD_POLICY{100};
constexpr PressDurationPolicy TEACHING_POLICY{
    TEACHING_LONG_PRESS_THRESHOLD_MS};
int failure_count = 0;

void check(bool condition,
           const char* expression,
           const char* test_name,
           int line) {
  if (condition) {
    return;
  }

  ++failure_count;
  std::cerr << "FAIL: " << test_name << " line=" << line
            << " check=" << expression << '\n';
}

#define CHECK(test_name, expression) \
  check((expression), #expression, (test_name), __LINE__)

void testInitializationPolicies() {
  const char* test = "initialization policies";

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 123);
  CHECK(test, model.state == PressSequenceState::Ready);
  CHECK(test, model.press_started_at_ms == 123);
  CHECK(test, model.short_press_count == 0);
  CHECK(test, model.long_press_count == 0);
  CHECK(test, model.fault_reason == PressFaultReason::None);

  model = makeInitialPressDurationModel(ButtonState::Pressed, 456);
  CHECK(test, model.state == PressSequenceState::SuppressingBootHold);
  CHECK(test, model.press_started_at_ms == 456);
  CHECK(test, model.short_press_count == 0);
  CHECK(test, model.long_press_count == 0);
  CHECK(test, model.fault_reason == PressFaultReason::None);

  model = makeInitialPressDurationModel(
      static_cast<ButtonState>(255), 789);
  CHECK(test, model.state == PressSequenceState::Fault);
  CHECK(test, model.press_started_at_ms == 789);
  CHECK(test, model.short_press_count == 0);
  CHECK(test, model.long_press_count == 0);
  CHECK(test,
        model.fault_reason == PressFaultReason::InvalidInitialButtonState);
}

void testNoneEventsAreInert() {
  const char* test = "None events are inert";

  const PressDurationModel ready{
      PressSequenceState::Ready, 42, 7, 11, PressFaultReason::None};
  PressDurationResult result =
      stepPressDuration(ready, ButtonEvent::None, 100000, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 42);
  CHECK(test, result.next.short_press_count == 7);
  CHECK(test, result.next.long_press_count == 11);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  const PressDurationModel timing{
      PressSequenceState::TimingPress, 50, 13, 17, PressFaultReason::None};
  result = stepPressDuration(timing, ButtonEvent::None, 100000,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 50);
  CHECK(test, result.next.short_press_count == 13);
  CHECK(test, result.next.long_press_count == 17);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  const PressDurationModel suppressing{
      PressSequenceState::SuppressingBootHold,
      75,
      19,
      23,
      PressFaultReason::None};
  result = stepPressDuration(suppressing, ButtonEvent::None, 100000,
                             STANDARD_POLICY);
  CHECK(test,
        result.next.state == PressSequenceState::SuppressingBootHold);
  CHECK(test, result.next.press_started_at_ms == 75);
  CHECK(test, result.next.short_press_count == 19);
  CHECK(test, result.next.long_press_count == 23);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);
}

void testThresholdBoundariesAndReleaseOnlyGesture() {
  const char* test = "threshold boundaries and release-only gesture";

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 5);
  PressDurationResult result =
      stepPressDuration(model, ButtonEvent::Pressed, 1000, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 1000);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.transition == PressTransitionReason::PressStarted);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);
  model = result.next;

  result =
      stepPressDuration(model, ButtonEvent::None, 1099, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 1000);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Released, 1099,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 1000);
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 99);

  result = stepPressDuration(result.next, ButtonEvent::None, 5000,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  model = makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed, 2000,
                            STANDARD_POLICY)
              .next;
  result = stepPressDuration(model, ButtonEvent::Released, 2100,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 2000);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 100);

  model = makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed, 3000,
                            STANDARD_POLICY)
              .next;
  result =
      stepPressDuration(model, ButtonEvent::None, 3101, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Released, 3101,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 101);
}

void testTeachingThresholdAt9991000And1001Ms() {
  const char* test = "teaching threshold at 999, 1000, and 1001 ms";
  CHECK(test, TEACHING_LONG_PRESS_THRESHOLD_MS == 1000);

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed, 100,
                            TEACHING_POLICY)
              .next;
  PressDurationResult result = stepPressDuration(
      model, ButtonEvent::Released, 1099, TEACHING_POLICY);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 999);
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);

  model = makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed, 200,
                            TEACHING_POLICY)
              .next;
  result = stepPressDuration(model, ButtonEvent::Released, 1200,
                             TEACHING_POLICY);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 1000);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);

  model = makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed, 300,
                            TEACHING_POLICY)
              .next;
  result = stepPressDuration(model, ButtonEvent::Released, 1301,
                             TEACHING_POLICY);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 1001);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
}

void testBootHoldSuppressionAndRearming() {
  const char* test = "boot-held release suppresses and re-arms";

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Pressed, 400);
  PressDurationResult result =
      stepPressDuration(model, ButtonEvent::None, 10000, STANDARD_POLICY);
  CHECK(test,
        result.next.state == PressSequenceState::SuppressingBootHold);
  CHECK(test, result.next.press_started_at_ms == 400);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Released, 10001,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 400);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test,
        result.transition == PressTransitionReason::BootHoldReleased);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Pressed, 10100,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 10100);
  CHECK(test, result.transition == PressTransitionReason::PressStarted);
  CHECK(test, result.gesture == PressGesture::None);
  model = result.next;

  result = stepPressDuration(model, ButtonEvent::Released, 10199,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 99);
}

void testUnexpectedEdgeFaults() {
  const char* release_test = "unexpected release fault";
  const PressDurationModel ready{
      PressSequenceState::Ready, 70, 3, 5, PressFaultReason::None};
  PressDurationResult result =
      stepPressDuration(ready, ButtonEvent::Released, 80, STANDARD_POLICY);
  CHECK(release_test, result.next.state == PressSequenceState::Fault);
  CHECK(release_test, result.next.press_started_at_ms == 70);
  CHECK(release_test, result.next.short_press_count == 3);
  CHECK(release_test, result.next.long_press_count == 5);
  CHECK(release_test,
        result.next.fault_reason == PressFaultReason::UnexpectedReleased);
  CHECK(release_test,
        result.transition == PressTransitionReason::FaultEntered);
  CHECK(release_test, result.gesture == PressGesture::None);
  CHECK(release_test, result.gesture_duration_ms == 0);

  const char* duplicate_test = "duplicate press fault";
  PressDurationModel timing =
      stepPressDuration(
          makeInitialPressDurationModel(ButtonState::Released, 0),
          ButtonEvent::Pressed, 100, STANDARD_POLICY)
          .next;
  result = stepPressDuration(timing, ButtonEvent::Pressed, 101,
                             STANDARD_POLICY);
  CHECK(duplicate_test, result.next.state == PressSequenceState::Fault);
  CHECK(duplicate_test, result.next.press_started_at_ms == 100);
  CHECK(duplicate_test, result.next.short_press_count == 0);
  CHECK(duplicate_test, result.next.long_press_count == 0);
  CHECK(duplicate_test,
        result.next.fault_reason == PressFaultReason::UnexpectedPressed);
  CHECK(duplicate_test,
        result.transition == PressTransitionReason::FaultEntered);
  CHECK(duplicate_test, result.gesture == PressGesture::None);
  CHECK(duplicate_test, result.gesture_duration_ms == 0);

  const PressDurationModel suppressing{
      PressSequenceState::SuppressingBootHold,
      200,
      7,
      11,
      PressFaultReason::None};
  result = stepPressDuration(suppressing, ButtonEvent::Pressed, 300,
                             STANDARD_POLICY);
  CHECK(duplicate_test, result.next.state == PressSequenceState::Fault);
  CHECK(duplicate_test, result.next.press_started_at_ms == 200);
  CHECK(duplicate_test, result.next.short_press_count == 7);
  CHECK(duplicate_test, result.next.long_press_count == 11);
  CHECK(duplicate_test,
        result.next.fault_reason == PressFaultReason::UnexpectedPressed);
  CHECK(duplicate_test,
        result.transition == PressTransitionReason::FaultEntered);
  CHECK(duplicate_test, result.gesture == PressGesture::None);
  CHECK(duplicate_test, result.gesture_duration_ms == 0);
}

void testValidationPrecedenceAndFaultLatch() {
  const char* test = "validation precedence and fault latch";
  const ButtonEvent invalid_event = static_cast<ButtonEvent>(255);

  const PressDurationModel ready{
      PressSequenceState::Ready, 10, 2, 3, PressFaultReason::None};
  PressDurationResult result =
      stepPressDuration(ready, invalid_event, 20, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test, result.next.press_started_at_ms == 10);
  CHECK(test, result.next.short_press_count == 2);
  CHECK(test, result.next.long_press_count == 3);
  CHECK(test, result.next.fault_reason == PressFaultReason::InvalidEvent);
  CHECK(test, result.transition == PressTransitionReason::FaultEntered);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  const PressDurationModel invalid_state{
      static_cast<PressSequenceState>(255),
      30,
      5,
      7,
      PressFaultReason::None};
  result = stepPressDuration(invalid_state, ButtonEvent::None, 40,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test, result.next.press_started_at_ms == 30);
  CHECK(test, result.next.short_press_count == 5);
  CHECK(test, result.next.long_press_count == 7);
  CHECK(test, result.next.fault_reason == PressFaultReason::InvalidState);
  CHECK(test, result.transition == PressTransitionReason::FaultEntered);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result =
      stepPressDuration(invalid_state, invalid_event, 50, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test, result.next.fault_reason == PressFaultReason::InvalidState);
  CHECK(test, result.transition == PressTransitionReason::FaultEntered);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  PressDurationResult entered = stepPressDuration(
      ready, ButtonEvent::Released, 60, STANDARD_POLICY);
  CHECK(test,
        entered.next.fault_reason == PressFaultReason::UnexpectedReleased);
  result = stepPressDuration(entered.next, invalid_event, 100000,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test, result.next.press_started_at_ms == 10);
  CHECK(test, result.next.short_press_count == 2);
  CHECK(test, result.next.long_press_count == 3);
  CHECK(test,
        result.next.fault_reason == PressFaultReason::UnexpectedReleased);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Pressed, 200000,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test, result.next.press_started_at_ms == 10);
  CHECK(test, result.next.short_press_count == 2);
  CHECK(test, result.next.long_press_count == 3);
  CHECK(test,
        result.next.fault_reason == PressFaultReason::UnexpectedReleased);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  const PressDurationModel invalid_initial =
      makeInitialPressDurationModel(static_cast<ButtonState>(255), 70);
  result = stepPressDuration(invalid_initial, ButtonEvent::Released, 80,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Fault);
  CHECK(test,
        result.next.fault_reason ==
            PressFaultReason::InvalidInitialButtonState);
  CHECK(test, result.next.press_started_at_ms == 70);
  CHECK(test, result.transition == PressTransitionReason::None);
}

void testTimestampRolloverForBothGestures() {
  const char* test = "timestamp rollover for short and long gestures";
  constexpr PressDurationPolicy rollover_policy{32};

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed,
                            UINT32_C(0xFFFFFFF0), rollover_policy)
              .next;
  PressDurationResult result = stepPressDuration(
      model, ButtonEvent::Released, UINT32_C(0x0000000F), rollover_policy);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == UINT32_C(0xFFFFFFF0));
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 31);

  model = makeInitialPressDurationModel(ButtonState::Released, 0);
  model = stepPressDuration(model, ButtonEvent::Pressed,
                            UINT32_C(0xFFFFFFF0), rollover_policy)
              .next;
  result = stepPressDuration(model, ButtonEvent::Released,
                             UINT32_C(0x00000010), rollover_policy);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == UINT32_C(0xFFFFFFF0));
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 32);
}

void testZeroThreshold() {
  const char* test = "zero threshold classifies zero duration as long";
  constexpr PressDurationPolicy zero_policy{0};

  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  PressDurationResult result =
      stepPressDuration(model, ButtonEvent::Pressed, 123, zero_policy);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.transition == PressTransitionReason::PressStarted);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result =
      stepPressDuration(result.next, ButtonEvent::Released, 123, zero_policy);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 0);
}

void testSeededMetadataAndCounterWrap() {
  const char* test = "seeded metadata and uint32 counter wrap";

  const PressDurationModel seeded{
      PressSequenceState::Ready, 4321, 7, 11, PressFaultReason::None};
  PressDurationResult result =
      stepPressDuration(seeded, ButtonEvent::Pressed, 5000,
                        STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 5000);
  CHECK(test, result.next.short_press_count == 7);
  CHECK(test, result.next.long_press_count == 11);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.transition == PressTransitionReason::PressStarted);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.gesture_duration_ms == 0);

  result = stepPressDuration(result.next, ButtonEvent::Released, 5099,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 5000);
  CHECK(test, result.next.short_press_count == 8);
  CHECK(test, result.next.long_press_count == 11);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 99);

  const std::uint32_t maximum =
      std::numeric_limits<std::uint32_t>::max();
  const PressDurationModel wrapping_short{
      PressSequenceState::TimingPress,
      100,
      maximum,
      31,
      PressFaultReason::None};
  result = stepPressDuration(wrapping_short, ButtonEvent::Released, 199,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 100);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 31);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 99);

  const PressDurationModel wrapping_long{
      PressSequenceState::TimingPress,
      200,
      37,
      maximum,
      PressFaultReason::None};
  result = stepPressDuration(wrapping_long, ButtonEvent::Released, 300,
                             STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.press_started_at_ms == 200);
  CHECK(test, result.next.short_press_count == 37);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 100);
}

void testDebouncerDeliveryTimesDefineDuration() {
  const char* test = "debouncer delivery times define gesture duration";
  constexpr PressDurationPolicy policy{1000};
  ButtonDebouncer button(25);
  button.reset(ButtonState::Released, 0);
  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Released, 0);

  ButtonEvent event = button.update(ButtonState::Pressed, 100);
  CHECK(test, event == ButtonEvent::None);
  PressDurationResult result =
      stepPressDuration(model, event, 100, policy);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.transition == PressTransitionReason::None);
  model = result.next;

  event = button.update(ButtonState::Pressed, 140);
  CHECK(test, event == ButtonEvent::Pressed);
  result = stepPressDuration(model, event, 140, policy);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 140);
  CHECK(test, result.transition == PressTransitionReason::PressStarted);
  CHECK(test, result.gesture == PressGesture::None);
  model = result.next;

  event = button.update(ButtonState::Released, 1105);
  CHECK(test, event == ButtonEvent::None);
  result = stepPressDuration(model, event, 1105, policy);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  CHECK(test, result.next.press_started_at_ms == 140);
  CHECK(test, result.transition == PressTransitionReason::None);
  CHECK(test, result.gesture == PressGesture::None);
  model = result.next;

  event = button.update(ButtonState::Released, 1130);
  CHECK(test, event == ButtonEvent::Released);
  result = stepPressDuration(model, event, 1130, policy);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.next.short_press_count == 1);
  CHECK(test, result.next.long_press_count == 0);
  CHECK(test, result.next.fault_reason == PressFaultReason::None);
  CHECK(test,
        result.transition == PressTransitionReason::GestureClassified);
  CHECK(test, result.gesture == PressGesture::ShortPress);
  CHECK(test, result.gesture_duration_ms == 990);
}

void testBootHeldDebouncerIntegration() {
  const char* test = "boot-held debouncer release arms without gesture";
  ButtonDebouncer button(25);
  button.reset(ButtonState::Pressed, 0);
  PressDurationModel model =
      makeInitialPressDurationModel(ButtonState::Pressed, 0);

  ButtonEvent event = button.update(ButtonState::Released, 100);
  CHECK(test, event == ButtonEvent::None);
  PressDurationResult result =
      stepPressDuration(model, event, 100, STANDARD_POLICY);
  CHECK(test,
        result.next.state == PressSequenceState::SuppressingBootHold);
  model = result.next;

  event = button.update(ButtonState::Released, 124);
  CHECK(test, event == ButtonEvent::None);
  result = stepPressDuration(model, event, 124, STANDARD_POLICY);
  CHECK(test,
        result.next.state == PressSequenceState::SuppressingBootHold);
  model = result.next;

  event = button.update(ButtonState::Released, 125);
  CHECK(test, event == ButtonEvent::Released);
  result = stepPressDuration(model, event, 125, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.transition == PressTransitionReason::BootHoldReleased);
  CHECK(test, result.gesture == PressGesture::None);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 0);
  model = result.next;

  CHECK(test, button.update(ButtonState::Pressed, 200) == ButtonEvent::None);
  event = button.update(ButtonState::Pressed, 225);
  CHECK(test, event == ButtonEvent::Pressed);
  result = stepPressDuration(model, event, 225, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::TimingPress);
  model = result.next;

  CHECK(test, button.update(ButtonState::Released, 300) == ButtonEvent::None);
  event = button.update(ButtonState::Released, 325);
  CHECK(test, event == ButtonEvent::Released);
  result = stepPressDuration(model, event, 325, STANDARD_POLICY);
  CHECK(test, result.next.state == PressSequenceState::Ready);
  CHECK(test, result.gesture == PressGesture::LongPress);
  CHECK(test, result.gesture_duration_ms == 100);
  CHECK(test, result.next.short_press_count == 0);
  CHECK(test, result.next.long_press_count == 1);
}

void testRgbIntentMapping() {
  const char* test = "RGB intent mapping";

  PressRgbIntent intent = pressRgbIntentFor(PressSequenceState::Ready);
  CHECK(test, !intent.red_on && intent.green_on && !intent.blue_on);

  intent = pressRgbIntentFor(PressSequenceState::TimingPress);
  CHECK(test, intent.red_on && intent.green_on && !intent.blue_on);

  intent = pressRgbIntentFor(PressSequenceState::SuppressingBootHold);
  CHECK(test, intent.red_on && !intent.green_on && !intent.blue_on);

  intent = pressRgbIntentFor(PressSequenceState::Fault);
  CHECK(test, intent.red_on && !intent.green_on && intent.blue_on);

  intent = pressRgbIntentFor(static_cast<PressSequenceState>(255));
  CHECK(test, intent.red_on && !intent.green_on && intent.blue_on);
}

#undef CHECK

}  // namespace

int main() {
  testInitializationPolicies();
  testNoneEventsAreInert();
  testThresholdBoundariesAndReleaseOnlyGesture();
  testTeachingThresholdAt9991000And1001Ms();
  testBootHoldSuppressionAndRearming();
  testUnexpectedEdgeFaults();
  testValidationPrecedenceAndFaultLatch();
  testTimestampRolloverForBothGestures();
  testZeroThreshold();
  testSeededMetadataAndCounterWrap();
  testDebouncerDeliveryTimesDefineDuration();
  testBootHeldDebouncerIntegration();
  testRgbIntentMapping();

  if (failure_count != 0) {
    std::cerr << failure_count << " press-duration test(s) failed\n";
    return 1;
  }

  std::cout << "All press-duration tests passed\n";
  return 0;
}

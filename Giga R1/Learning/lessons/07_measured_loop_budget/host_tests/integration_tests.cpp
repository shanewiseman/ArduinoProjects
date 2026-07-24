#include "../gesture_routing.h"
#include "../press_duration.h"
#include "../traffic_controller.h"

#include <iostream>

using giga_learning::ButtonEvent;
using giga_learning::ButtonDebouncer;
using giga_learning::ButtonState;
using giga_learning::ControllerEvent;
using giga_learning::GestureRoute;
using giga_learning::PressDurationModel;
using giga_learning::PressDurationPolicy;
using giga_learning::PressDurationResult;
using giga_learning::PressGesture;
using giga_learning::PressSequenceState;
using giga_learning::StepResult;
using giga_learning::TrafficControllerModel;
using giga_learning::TrafficState;
using giga_learning::TrafficTiming;
using giga_learning::TransitionReason;
using giga_learning::makeInitialController;
using giga_learning::makeInitialPressDurationModel;
using giga_learning::routeGesture;
using giga_learning::stepPressDuration;
using giga_learning::stepTrafficController;

namespace {

constexpr TrafficTiming TRAFFIC_TIMING{2000, 4000};
constexpr PressDurationPolicy PRESS_POLICY{1000};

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

TrafficControllerModel makeStoppedCycle() {
  TrafficControllerModel model = makeInitialController(0);
  model = stepTrafficController(model, ControllerEvent::PedestrianRequest, 0,
                                TRAFFIC_TIMING)
              .next;
  return stepTrafficController(model, ControllerEvent::None, 2000,
                               TRAFFIC_TIMING)
      .next;
}

void testGestureRoutingPolicy() {
  const char* test = "gesture routing policy";

  GestureRoute route = routeGesture(PressGesture::None);
  CHECK(test, route.traffic_event == ControllerEvent::None);
  CHECK(test, !route.status_requested);

  route = routeGesture(PressGesture::ShortPress);
  CHECK(test,
        route.traffic_event == ControllerEvent::PedestrianRequest);
  CHECK(test, !route.status_requested);

  route = routeGesture(PressGesture::LongPress);
  CHECK(test, route.traffic_event == ControllerEvent::None);
  CHECK(test, route.status_requested);

  route = routeGesture(static_cast<PressGesture>(255));
  CHECK(test, route.traffic_event == ControllerEvent::None);
  CHECK(test, !route.status_requested);
}

void testShortPressAtStoppedDeadlineIsIgnoredBeforeTransition() {
  const char* test = "short press at stopped deadline";
  const TrafficControllerModel stopped = makeStoppedCycle();
  CHECK(test, stopped.state == TrafficState::VehiclesStopped);
  CHECK(test, stopped.state_entered_at_ms == 2000);

  PressDurationModel press =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  PressDurationResult press_result =
      stepPressDuration(press, ButtonEvent::Pressed, 5900, PRESS_POLICY);
  CHECK(test, press_result.next.state == PressSequenceState::TimingPress);
  CHECK(test, press_result.gesture == PressGesture::None);
  press = press_result.next;

  press_result =
      stepPressDuration(press, ButtonEvent::Released, 6000, PRESS_POLICY);
  CHECK(test, press_result.gesture == PressGesture::ShortPress);
  CHECK(test, press_result.gesture_duration_ms == 100);
  const GestureRoute route = routeGesture(press_result.gesture);
  CHECK(test,
        route.traffic_event == ControllerEvent::PedestrianRequest);
  CHECK(test, !route.status_requested);

  const StepResult traffic_result = stepTrafficController(
      stopped, route.traffic_event, 6000, TRAFFIC_TIMING);
  CHECK(test, traffic_result.request_ignored);
  CHECK(test, traffic_result.next.ignored_request_count == 1);
  CHECK(test, traffic_result.next.accepted_request_count == 1);
  CHECK(test, traffic_result.next.completed_cycle_count == 1);
  CHECK(test, traffic_result.transition == TransitionReason::StopElapsed);
  CHECK(test, traffic_result.next.state == TrafficState::VehiclesGo);
  CHECK(test, traffic_result.next.state_entered_at_ms == 6000);
}

void testShortPressAfterStoppedDeadlineIsAccepted() {
  const char* test = "short press after stopped deadline";
  TrafficControllerModel traffic = makeStoppedCycle();

  PressDurationModel press =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  PressDurationResult press_result =
      stepPressDuration(press, ButtonEvent::Pressed, 5900, PRESS_POLICY);
  CHECK(test, press_result.next.state == PressSequenceState::TimingPress);
  press = press_result.next;

  StepResult traffic_result = stepTrafficController(
      traffic, ControllerEvent::None, 6000, TRAFFIC_TIMING);
  CHECK(test, traffic_result.transition == TransitionReason::StopElapsed);
  CHECK(test, traffic_result.next.state == TrafficState::VehiclesGo);
  CHECK(test, !traffic_result.request_ignored);
  traffic = traffic_result.next;

  press_result =
      stepPressDuration(press, ButtonEvent::Released, 6001, PRESS_POLICY);
  CHECK(test, press_result.gesture == PressGesture::ShortPress);
  CHECK(test, press_result.gesture_duration_ms == 101);
  const GestureRoute route = routeGesture(press_result.gesture);
  CHECK(test,
        route.traffic_event == ControllerEvent::PedestrianRequest);
  CHECK(test, !route.status_requested);

  traffic_result = stepTrafficController(
      traffic, route.traffic_event, 6001, TRAFFIC_TIMING);
  CHECK(test,
        traffic_result.transition == TransitionReason::RequestAccepted);
  CHECK(test, traffic_result.next.state == TrafficState::VehiclesWarning);
  CHECK(test, traffic_result.next.state_entered_at_ms == 6001);
  CHECK(test, !traffic_result.request_ignored);
  CHECK(test, traffic_result.next.accepted_request_count == 2);
  CHECK(test, traffic_result.next.ignored_request_count == 0);
  CHECK(test, traffic_result.next.completed_cycle_count == 1);
}

void testLongPressNeverCreatesTrafficRequest() {
  const char* test = "long press never creates traffic request";
  PressDurationModel press =
      makeInitialPressDurationModel(ButtonState::Released, 0);
  press = stepPressDuration(press, ButtonEvent::Pressed, 1000, PRESS_POLICY)
              .next;

  const PressDurationResult press_result =
      stepPressDuration(press, ButtonEvent::Released, 2000, PRESS_POLICY);
  CHECK(test, press_result.gesture == PressGesture::LongPress);
  CHECK(test, press_result.gesture_duration_ms == 1000);
  CHECK(test, press_result.next.long_press_count == 1);
  CHECK(test, press_result.next.short_press_count == 0);

  const GestureRoute route = routeGesture(press_result.gesture);
  CHECK(test, route.traffic_event == ControllerEvent::None);
  CHECK(test, route.status_requested);

  const TrafficControllerModel initial = makeInitialController(0);
  const StepResult traffic_result = stepTrafficController(
      initial, route.traffic_event, 2000, TRAFFIC_TIMING);
  CHECK(test, traffic_result.next.state == TrafficState::VehiclesGo);
  CHECK(test, traffic_result.transition == TransitionReason::None);
  CHECK(test, !traffic_result.request_ignored);
  CHECK(test, traffic_result.next.accepted_request_count == 0);
  CHECK(test, traffic_result.next.ignored_request_count == 0);
}

void testRawSamplesComposeThroughDeadlineRequest() {
  const char* test = "raw samples compose through stopped deadline request";
  const TrafficControllerModel stopped = makeStoppedCycle();
  ButtonDebouncer button(25);
  button.reset(ButtonState::Released, 0);
  PressDurationModel press =
      makeInitialPressDurationModel(ButtonState::Released, 0);

  ButtonEvent event = button.update(ButtonState::Pressed, 5875);
  CHECK(test, event == ButtonEvent::None);
  PressDurationResult press_result =
      stepPressDuration(press, event, 5875, PRESS_POLICY);
  CHECK(test, press_result.next.state == PressSequenceState::Ready);
  press = press_result.next;

  event = button.update(ButtonState::Pressed, 5900);
  CHECK(test, event == ButtonEvent::Pressed);
  press_result = stepPressDuration(press, event, 5900, PRESS_POLICY);
  CHECK(test, press_result.next.state == PressSequenceState::TimingPress);
  press = press_result.next;

  event = button.update(ButtonState::Released, 5975);
  CHECK(test, event == ButtonEvent::None);
  press_result = stepPressDuration(press, event, 5975, PRESS_POLICY);
  CHECK(test, press_result.next.state == PressSequenceState::TimingPress);
  press = press_result.next;

  event = button.update(ButtonState::Released, 6000);
  CHECK(test, event == ButtonEvent::Released);
  press_result = stepPressDuration(press, event, 6000, PRESS_POLICY);
  CHECK(test, press_result.gesture == PressGesture::ShortPress);
  CHECK(test, press_result.gesture_duration_ms == 100);

  const GestureRoute route = routeGesture(press_result.gesture);
  const StepResult traffic_result = stepTrafficController(
      stopped, route.traffic_event, 6000, TRAFFIC_TIMING);
  CHECK(test, traffic_result.request_ignored);
  CHECK(test, traffic_result.transition == TransitionReason::StopElapsed);
  CHECK(test, traffic_result.next.state == TrafficState::VehiclesGo);
  CHECK(test, traffic_result.next.ignored_request_count == 1);
  CHECK(test, traffic_result.next.completed_cycle_count == 1);
}

}  // namespace

int main() {
  testGestureRoutingPolicy();
  testShortPressAtStoppedDeadlineIsIgnoredBeforeTransition();
  testShortPressAfterStoppedDeadlineIsAccepted();
  testLongPressNeverCreatesTrafficRequest();
  testRawSamplesComposeThroughDeadlineRequest();

  if (failure_count != 0) {
    std::cerr << failure_count << " integration test(s) failed\n";
    return 1;
  }

  std::cout << "All integration tests passed\n";
  return 0;
}

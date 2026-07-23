#include "../traffic_controller.h"
#include "../button_debouncer.h"

#include <cstdint>
#include <iostream>

using giga_learning::ButtonDebouncer;
using giga_learning::ButtonEvent;
using giga_learning::ButtonState;
using giga_learning::ControllerEvent;
using giga_learning::FaultReason;
using giga_learning::RgbIntent;
using giga_learning::StepResult;
using giga_learning::TrafficControllerModel;
using giga_learning::TrafficState;
using giga_learning::TrafficTiming;
using giga_learning::TransitionReason;
using giga_learning::makeInitialController;
using giga_learning::rgbIntentFor;
using giga_learning::stepTrafficController;

namespace {

constexpr TrafficTiming TIMING{2000, 4000};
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

ControllerEvent controllerEventFrom(ButtonEvent event) {
  return event == ButtonEvent::Pressed
             ? ControllerEvent::PedestrianRequest
             : ControllerEvent::None;
}

void testInitialAndIdleState() {
  const char* test = "initial and idle state";
  const TrafficControllerModel initial = makeInitialController(100);

  CHECK(test, initial.state == TrafficState::VehiclesGo);
  CHECK(test, initial.state_entered_at_ms == 100);
  CHECK(test, initial.accepted_request_count == 0);
  CHECK(test, initial.ignored_request_count == 0);
  CHECK(test, initial.completed_cycle_count == 0);
  CHECK(test, initial.fault_reason == FaultReason::None);

  const StepResult idle =
      stepTrafficController(initial, ControllerEvent::None, 100000, TIMING);
  CHECK(test, idle.next.state == TrafficState::VehiclesGo);
  CHECK(test, idle.next.state_entered_at_ms == 100);
  CHECK(test, idle.transition == TransitionReason::None);
}

void testMetadataPreservationAndRequestReanchor() {
  const char* test = "metadata preservation and request re-anchor";
  TrafficControllerModel model = makeInitialController(100);
  model.accepted_request_count = 7;
  model.ignored_request_count = 11;
  model.completed_cycle_count = 13;

  StepResult result =
      stepTrafficController(model, ControllerEvent::None, 250, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesGo);
  CHECK(test, result.next.state_entered_at_ms == 100);
  CHECK(test, result.next.accepted_request_count == 7);
  CHECK(test, result.next.ignored_request_count == 11);
  CHECK(test, result.next.completed_cycle_count == 13);
  CHECK(test, result.next.fault_reason == FaultReason::None);
  CHECK(test, result.transition == TransitionReason::None);
  CHECK(test, !result.request_ignored);
  CHECK(test, result.transition_lateness_ms == 0);

  result = stepTrafficController(model, ControllerEvent::PedestrianRequest, 300,
                                 TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesWarning);
  CHECK(test, result.next.state_entered_at_ms == 300);
  CHECK(test, result.next.accepted_request_count == 8);
  CHECK(test, result.next.ignored_request_count == 11);
  CHECK(test, result.next.completed_cycle_count == 13);
  CHECK(test, result.next.fault_reason == FaultReason::None);
  CHECK(test, result.transition == TransitionReason::RequestAccepted);
  CHECK(test, !result.request_ignored);
  CHECK(test, result.transition_lateness_ms == 0);
}

void testNominalCycleAndBoundaries() {
  const char* test = "nominal cycle and exact boundaries";
  TrafficControllerModel model = makeInitialController(100);

  StepResult result = stepTrafficController(
      model, ControllerEvent::PedestrianRequest, 100, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesWarning);
  CHECK(test, result.transition == TransitionReason::RequestAccepted);
  CHECK(test, result.next.accepted_request_count == 1);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::None, 2099, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesWarning);
  CHECK(test, result.transition == TransitionReason::None);

  result = stepTrafficController(model, ControllerEvent::None, 2100, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.transition == TransitionReason::WarningElapsed);
  CHECK(test, result.transition_lateness_ms == 0);
  CHECK(test, result.next.state_entered_at_ms == 2100);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::None, 6099, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.transition == TransitionReason::None);

  result = stepTrafficController(model, ControllerEvent::None, 6100, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesGo);
  CHECK(test, result.transition == TransitionReason::StopElapsed);
  CHECK(test, result.next.completed_cycle_count == 1);
  CHECK(test, result.transition_lateness_ms == 0);
}

void testBusyRequestAndSimultaneousDeadline() {
  const char* test = "busy request and simultaneous deadline";
  TrafficControllerModel model = makeInitialController(0);
  model = stepTrafficController(model, ControllerEvent::PedestrianRequest, 0,
                                TIMING)
              .next;

  StepResult result = stepTrafficController(
      model, ControllerEvent::PedestrianRequest, 100, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesWarning);
  CHECK(test, result.request_ignored);
  CHECK(test, result.next.ignored_request_count == 1);
  CHECK(test, result.transition == TransitionReason::None);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::PedestrianRequest,
                                 2000, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.request_ignored);
  CHECK(test, result.next.ignored_request_count == 2);
  CHECK(test, result.transition == TransitionReason::WarningElapsed);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::PedestrianRequest,
                                 2500, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.request_ignored);
  CHECK(test, result.next.ignored_request_count == 3);
  CHECK(test, result.transition == TransitionReason::None);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::PedestrianRequest,
                                 6000, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesGo);
  CHECK(test, result.request_ignored);
  CHECK(test, result.next.ignored_request_count == 4);
  CHECK(test, result.next.completed_cycle_count == 1);
  CHECK(test, result.transition == TransitionReason::StopElapsed);
  CHECK(test, result.transition_lateness_ms == 0);
  CHECK(test, result.next.state_entered_at_ms == 6000);
}

void testLateUpdateDoesNotSkipState() {
  const char* test = "late update does not skip state";
  TrafficControllerModel model = makeInitialController(0);
  model = stepTrafficController(model, ControllerEvent::PedestrianRequest, 0,
                                TIMING)
              .next;

  StepResult result =
      stepTrafficController(model, ControllerEvent::None, 5000, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.transition == TransitionReason::WarningElapsed);
  CHECK(test, result.transition_lateness_ms == 3000);
  CHECK(test, result.next.state_entered_at_ms == 5000);
  model = result.next;

  result = stepTrafficController(model, ControllerEvent::None, 5000, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.transition == TransitionReason::None);

  result = stepTrafficController(model, ControllerEvent::PedestrianRequest,
                                 10000, TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesGo);
  CHECK(test, result.transition == TransitionReason::StopElapsed);
  CHECK(test, result.transition_lateness_ms == 1000);
  CHECK(test, result.next.state_entered_at_ms == 10000);
  CHECK(test, result.request_ignored);
  CHECK(test, result.next.ignored_request_count == 1);
  CHECK(test, result.next.completed_cycle_count == 1);
}

void testTimestampRollover() {
  const char* test = "timestamp rollover";
  TrafficControllerModel model =
      makeInitialController(UINT32_C(0xFFFFFF00));
  model = stepTrafficController(model, ControllerEvent::PedestrianRequest,
                                UINT32_C(0xFFFFFF00), TIMING)
              .next;

  StepResult result = stepTrafficController(
      model, ControllerEvent::None, UINT32_C(0x000006CF), TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesWarning);

  result = stepTrafficController(model, ControllerEvent::None,
                                 UINT32_C(0x000006D0), TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(test, result.transition == TransitionReason::WarningElapsed);
  CHECK(test, result.transition_lateness_ms == 0);

  model = makeInitialController(UINT32_C(0xFFFFFF00));
  model.state = TrafficState::VehiclesStopped;
  result = stepTrafficController(model, ControllerEvent::None,
                                 UINT32_C(0x00000E9F), TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesStopped);
  result = stepTrafficController(model, ControllerEvent::None,
                                 UINT32_C(0x00000EA0), TIMING);
  CHECK(test, result.next.state == TrafficState::VehiclesGo);
  CHECK(test, result.transition == TransitionReason::StopElapsed);
  CHECK(test, result.transition_lateness_ms == 0);
}

void testDebouncedEventDeliveryDefinesRequestTime() {
  const char* early_test = "debounced request delivered while stopped";
  TrafficControllerModel early_model = makeInitialController(0);
  early_model = stepTrafficController(
                    early_model, ControllerEvent::PedestrianRequest, 0,
                    TIMING)
                    .next;
  early_model = stepTrafficController(early_model, ControllerEvent::None,
                                      2000, TIMING)
                    .next;
  ButtonDebouncer early_button(25);
  early_button.reset(ButtonState::Released, 0);

  ButtonEvent event = early_button.update(ButtonState::Pressed, 5900);
  CHECK(early_test, event == ButtonEvent::None);
  event = early_button.update(ButtonState::Pressed, 5925);
  CHECK(early_test, event == ButtonEvent::Pressed);
  StepResult result = stepTrafficController(
      early_model, controllerEventFrom(event), 5925, TIMING);
  CHECK(early_test, result.next.state == TrafficState::VehiclesStopped);
  CHECK(early_test, result.request_ignored);
  CHECK(early_test, result.next.ignored_request_count == 1);

  result = stepTrafficController(result.next, ControllerEvent::None, 6000,
                                 TIMING);
  CHECK(early_test, result.next.state == TrafficState::VehiclesGo);
  CHECK(early_test, result.transition == TransitionReason::StopElapsed);

  const char* late_test = "raw press becomes request after stopped state";
  TrafficControllerModel late_model = makeInitialController(0);
  late_model = stepTrafficController(
                   late_model, ControllerEvent::PedestrianRequest, 0, TIMING)
                   .next;
  late_model = stepTrafficController(late_model, ControllerEvent::None, 2000,
                                     TIMING)
                   .next;
  ButtonDebouncer late_button(25);
  late_button.reset(ButtonState::Released, 0);

  event = late_button.update(ButtonState::Pressed, 5980);
  CHECK(late_test, event == ButtonEvent::None);
  event = late_button.update(ButtonState::Pressed, 6000);
  CHECK(late_test, event == ButtonEvent::None);
  result = stepTrafficController(late_model, controllerEventFrom(event), 6000,
                                 TIMING);
  CHECK(late_test, result.next.state == TrafficState::VehiclesGo);
  CHECK(late_test, result.transition == TransitionReason::StopElapsed);
  CHECK(late_test, !result.request_ignored);

  event = late_button.update(ButtonState::Pressed, 6005);
  CHECK(late_test, event == ButtonEvent::Pressed);
  result = stepTrafficController(result.next, controllerEventFrom(event), 6005,
                                 TIMING);
  CHECK(late_test, result.next.state == TrafficState::VehiclesWarning);
  CHECK(late_test, result.transition == TransitionReason::RequestAccepted);
  CHECK(late_test, result.next.accepted_request_count == 2);
  CHECK(late_test, result.next.ignored_request_count == 0);
}

void testFaultEntryAndLatch() {
  const char* test = "fault entry and latch";
  TrafficControllerModel invalid_state = makeInitialController(0);
  invalid_state.state = static_cast<TrafficState>(255);
  invalid_state.accepted_request_count = 3;
  invalid_state.ignored_request_count = 4;

  StepResult result = stepTrafficController(
      invalid_state, ControllerEvent::PedestrianRequest, 10, TIMING);
  CHECK(test, result.next.state == TrafficState::Fault);
  CHECK(test, result.next.fault_reason == FaultReason::InvalidState);
  CHECK(test, result.transition == TransitionReason::FaultEntered);
  CHECK(test, result.next.state_entered_at_ms == 10);
  CHECK(test, result.next.accepted_request_count == 3);
  CHECK(test, result.next.ignored_request_count == 4);

  TrafficControllerModel valid = makeInitialController(0);
  result = stepTrafficController(valid, static_cast<ControllerEvent>(255), 20,
                                 TIMING);
  CHECK(test, result.next.state == TrafficState::Fault);
  CHECK(test, result.next.fault_reason == FaultReason::InvalidEvent);

  TrafficControllerModel warning = stepTrafficController(
      makeInitialController(0), ControllerEvent::PedestrianRequest, 0, TIMING)
                                       .next;
  StepResult deadline_fault = stepTrafficController(
      warning, static_cast<ControllerEvent>(255), 2000, TIMING);
  CHECK(test, deadline_fault.next.state == TrafficState::Fault);
  CHECK(test, deadline_fault.next.fault_reason == FaultReason::InvalidEvent);
  CHECK(test, deadline_fault.transition == TransitionReason::FaultEntered);
  CHECK(test, deadline_fault.next.state_entered_at_ms == 2000);

  const std::uint32_t ignored_before = result.next.ignored_request_count;
  result = stepTrafficController(result.next,
                                 ControllerEvent::PedestrianRequest, 100000,
                                 TIMING);
  CHECK(test, result.next.state == TrafficState::Fault);
  CHECK(test, result.next.fault_reason == FaultReason::InvalidEvent);
  CHECK(test, result.transition == TransitionReason::None);
  CHECK(test, result.next.ignored_request_count == ignored_before + 1);
  CHECK(test, result.next.state_entered_at_ms == 20);

  const TrafficControllerModel latched = result.next;
  result = stepTrafficController(latched, static_cast<ControllerEvent>(255),
                                 200000, TIMING);
  CHECK(test, result.next.state == TrafficState::Fault);
  CHECK(test, result.next.fault_reason == FaultReason::InvalidEvent);
  CHECK(test, result.next.state_entered_at_ms == 20);
  CHECK(test, result.next.accepted_request_count ==
                  latched.accepted_request_count);
  CHECK(test,
        result.next.ignored_request_count == latched.ignored_request_count);
  CHECK(test, result.transition == TransitionReason::None);
}

void testRgbIntentMapping() {
  const char* test = "RGB intent mapping";

  RgbIntent intent = rgbIntentFor(TrafficState::VehiclesGo);
  CHECK(test, !intent.red_on && intent.green_on && !intent.blue_on);

  intent = rgbIntentFor(TrafficState::VehiclesWarning);
  CHECK(test, intent.red_on && intent.green_on && !intent.blue_on);

  intent = rgbIntentFor(TrafficState::VehiclesStopped);
  CHECK(test, intent.red_on && !intent.green_on && !intent.blue_on);

  intent = rgbIntentFor(TrafficState::Fault);
  CHECK(test, intent.red_on && !intent.green_on && intent.blue_on);

  intent = rgbIntentFor(static_cast<TrafficState>(255));
  CHECK(test, intent.red_on && !intent.green_on && intent.blue_on);
}

#undef CHECK

}  // namespace

int main() {
  testInitialAndIdleState();
  testMetadataPreservationAndRequestReanchor();
  testNominalCycleAndBoundaries();
  testBusyRequestAndSimultaneousDeadline();
  testLateUpdateDoesNotSkipState();
  testTimestampRollover();
  testDebouncedEventDeliveryDefinesRequestTime();
  testFaultEntryAndLatch();
  testRgbIntentMapping();

  if (failure_count != 0) {
    std::cerr << failure_count << " traffic controller test(s) failed\n";
    return 1;
  }

  std::cout << "All traffic controller tests passed\n";
  return 0;
}

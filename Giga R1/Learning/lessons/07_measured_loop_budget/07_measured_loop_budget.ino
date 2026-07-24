// Lesson 07: measure a cooperative service-point budget under declared loads.
// Wiring: D2 ---- normally-open button ---- GND

#include <Arduino.h>

#include "button_debouncer.h"
#include "gesture_routing.h"
#include "press_duration.h"
#include "service_budget.h"
#include "traffic_controller.h"

constexpr uint8_t BUTTON_PIN = 2;
constexpr std::uint32_t DEBOUNCE_INTERVAL_MS = 25;
constexpr std::uint32_t LONG_PRESS_THRESHOLD_MS =
    giga_learning::TEACHING_LONG_PRESS_THRESHOLD_MS;
constexpr std::uint32_t TIMING_WINDOW_MS = 30000;
constexpr std::uint32_t MAX_TRANSITION_LATENESS_MS = 3;
constexpr std::uint32_t INJECTED_STALL_MS = 0;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

constexpr giga_learning::PressDurationPolicy PRESS_POLICY{
    LONG_PRESS_THRESHOLD_MS};
constexpr giga_learning::TrafficTiming TRAFFIC_TIMING{2000, 4000};
constexpr giga_learning::ServiceBudget SERVICE_BUDGET{2000, 500};

giga_learning::ButtonDebouncer button(DEBOUNCE_INTERVAL_MS);
giga_learning::PressDurationModel press_model =
    giga_learning::makeInitialPressDurationModel(
        giga_learning::ButtonState::Released, 0);
giga_learning::TrafficControllerModel traffic_model =
    giga_learning::makeInitialController(0);
giga_learning::ServiceStats service_stats =
    giga_learning::makeServiceStats();
giga_learning::LatenessStats transition_lateness_stats =
    giga_learning::makeLatenessStats();

std::uint32_t timing_window_started_at_ms = 0;
std::uint32_t timing_window_id = 1;

// ---------------------------- Input adapter ---------------------------

giga_learning::ButtonState readObservedButtonState() {
  return digitalRead(BUTTON_PIN) == LOW
             ? giga_learning::ButtonState::Pressed
             : giga_learning::ButtonState::Released;
}

// --------------------------- Output adapter ---------------------------

void configureRgbLedPins() {
  digitalWrite(LEDR, LED_OFF);
  pinMode(LEDR, OUTPUT);
  digitalWrite(LEDR, LED_OFF);
  digitalWrite(LEDG, LED_OFF);
  pinMode(LEDG, OUTPUT);
  digitalWrite(LEDG, LED_OFF);
  digitalWrite(LEDB, LED_OFF);
  pinMode(LEDB, OUTPUT);
  digitalWrite(LEDB, LED_OFF);
}

void writeTrafficIntent(const giga_learning::RgbIntent& intent) {
  digitalWrite(LEDR, intent.red_on ? LED_ON : LED_OFF);
  digitalWrite(LEDG, intent.green_on ? LED_ON : LED_OFF);
  digitalWrite(LEDB, intent.blue_on ? LED_ON : LED_OFF);
}

void applyTrafficOutput() {
  writeTrafficIntent(giga_learning::rgbIntentFor(traffic_model.state));
}

// -------------------------- Diagnostics adapter -----------------------

const char* trafficStateName(giga_learning::TrafficState state) {
  switch (state) {
    case giga_learning::TrafficState::VehiclesGo:
      return "VEHICLES_GO";
    case giga_learning::TrafficState::VehiclesWarning:
      return "VEHICLES_WARNING";
    case giga_learning::TrafficState::VehiclesStopped:
      return "VEHICLES_STOPPED";
    case giga_learning::TrafficState::Fault:
      return "FAULT";
  }
  return "INVALID_STATE";
}

const char* trafficTransitionName(giga_learning::TransitionReason reason) {
  switch (reason) {
    case giga_learning::TransitionReason::None:
      return "NONE";
    case giga_learning::TransitionReason::RequestAccepted:
      return "REQUEST_ACCEPTED";
    case giga_learning::TransitionReason::WarningElapsed:
      return "WARNING_ELAPSED";
    case giga_learning::TransitionReason::StopElapsed:
      return "STOP_ELAPSED";
    case giga_learning::TransitionReason::FaultEntered:
      return "FAULT_ENTERED";
  }
  return "INVALID_REASON";
}

const char* pressStateName(giga_learning::PressSequenceState state) {
  switch (state) {
    case giga_learning::PressSequenceState::Ready:
      return "READY";
    case giga_learning::PressSequenceState::TimingPress:
      return "TIMING_PRESS";
    case giga_learning::PressSequenceState::SuppressingBootHold:
      return "SUPPRESSING_BOOT_HOLD";
    case giga_learning::PressSequenceState::Fault:
      return "FAULT";
  }
  return "INVALID_STATE";
}

const char* gestureName(giga_learning::PressGesture gesture) {
  switch (gesture) {
    case giga_learning::PressGesture::None:
      return "NONE";
    case giga_learning::PressGesture::ShortPress:
      return "SHORT_PRESS";
    case giga_learning::PressGesture::LongPress:
      return "LONG_PRESS";
  }
  return "INVALID_GESTURE";
}

const char* pressFaultName(giga_learning::PressFaultReason reason) {
  switch (reason) {
    case giga_learning::PressFaultReason::None:
      return "NONE";
    case giga_learning::PressFaultReason::InvalidInitialButtonState:
      return "INVALID_INITIAL_BUTTON_STATE";
    case giga_learning::PressFaultReason::InvalidState:
      return "INVALID_STATE";
    case giga_learning::PressFaultReason::InvalidEvent:
      return "INVALID_EVENT";
    case giga_learning::PressFaultReason::UnexpectedPressed:
      return "UNEXPECTED_PRESSED";
    case giga_learning::PressFaultReason::UnexpectedReleased:
      return "UNEXPECTED_RELEASED";
  }
  return "INVALID_FAULT_REASON";
}

void reportPressResult(const giga_learning::PressDurationResult& result,
                       std::uint32_t now_ms) {
  switch (result.transition) {
    case giga_learning::PressTransitionReason::None:
      return;
    case giga_learning::PressTransitionReason::PressStarted:
      Serial.print("PRESS_STARTED at_ms=");
      Serial.println(now_ms);
      return;
    case giga_learning::PressTransitionReason::BootHoldReleased:
      Serial.print("PRESS_ARMED_AFTER_BOOT_HOLD at_ms=");
      Serial.println(now_ms);
      return;
    case giga_learning::PressTransitionReason::GestureClassified:
      Serial.print("GESTURE kind=");
      Serial.print(gestureName(result.gesture));
      Serial.print(" duration_ms=");
      Serial.println(result.gesture_duration_ms);
      return;
    case giga_learning::PressTransitionReason::FaultEntered:
      Serial.print("PRESS_FAULT reason=");
      Serial.println(pressFaultName(result.next.fault_reason));
      return;
  }
}

void reportTrafficResult(const giga_learning::StepResult& result,
                         std::uint32_t now_ms) {
  if (result.transition != giga_learning::TransitionReason::None) {
    Serial.print("TRAFFIC transition=");
    Serial.print(trafficTransitionName(result.transition));
    Serial.print(" state=");
    Serial.print(trafficStateName(result.next.state));
    Serial.print(" at_ms=");
    Serial.print(now_ms);
    Serial.print(" late_ms=");
    Serial.print(result.transition_lateness_ms);
    Serial.print(" request_ignored=");
    Serial.println(result.request_ignored ? 1 : 0);
  } else if (result.request_ignored) {
    Serial.print("TRAFFIC request=IGNORED state=");
    Serial.println(trafficStateName(result.next.state));
  }
}

void reportLiveStatus(
    const giga_learning::ServiceStats& service_snapshot,
    const giga_learning::LatenessStats& lateness_snapshot) {
  Serial.print("STATUS traffic=");
  Serial.print(trafficStateName(traffic_model.state));
  Serial.print(" press=");
  Serial.print(pressStateName(press_model.state));
  Serial.print(" accepted=");
  Serial.print(traffic_model.accepted_request_count);
  Serial.print(" ignored=");
  Serial.print(traffic_model.ignored_request_count);
  Serial.print(" gap_max_us=");
  Serial.print(service_snapshot.max_observed_start_gap_us);
  Serial.print(" gap_misses=");
  Serial.print(service_snapshot.start_gap_miss_count);
  Serial.print(" work_max_us=");
  Serial.print(service_snapshot.max_observed_required_work_us);
  Serial.print(" work_misses=");
  Serial.print(service_snapshot.required_work_miss_count);
  Serial.print(" transition_late_max_ms=");
  Serial.print(lateness_snapshot.max_observed_lateness_ms);
  Serial.print(" transition_late_misses=");
  Serial.println(lateness_snapshot.miss_count);
}

void reportTimingResult(std::uint32_t completed_window_id,
                        std::uint32_t elapsed_window_ms,
                        const giga_learning::ServiceStats& snapshot,
                        const giga_learning::LatenessStats& lateness_snapshot) {
  Serial.print("TIMING_RESULT window=");
  Serial.print(completed_window_id);
  Serial.print(" elapsed_ms=");
  Serial.print(elapsed_window_ms);
  Serial.print(" observations=");
  Serial.print(snapshot.observation_count);
  Serial.print(" gaps=");
  Serial.print(snapshot.gap_observation_count);
  Serial.print(" gap_max_us=");
  Serial.print(snapshot.max_observed_start_gap_us);
  Serial.print(" gap_misses=");
  Serial.print(snapshot.start_gap_miss_count);
  Serial.print(" work_max_us=");
  Serial.print(snapshot.max_observed_required_work_us);
  Serial.print(" work_misses=");
  Serial.print(snapshot.required_work_miss_count);
  Serial.print(" timed_transitions=");
  Serial.print(lateness_snapshot.observation_count);
  Serial.print(" transition_late_max_ms=");
  Serial.print(lateness_snapshot.max_observed_lateness_ms);
  Serial.print(" transition_late_misses=");
  Serial.println(lateness_snapshot.miss_count);
}

void recordTransitionTiming(const giga_learning::StepResult& result) {
  const bool is_timed_transition =
      result.transition == giga_learning::TransitionReason::WarningElapsed ||
      result.transition == giga_learning::TransitionReason::StopElapsed;
  if (!is_timed_transition) {
    return;
  }

  const giga_learning::LatenessObservation observation =
      giga_learning::observeLateness(transition_lateness_stats,
                                     result.transition_lateness_ms,
                                     MAX_TRANSITION_LATENESS_MS);
  transition_lateness_stats = observation.next;
}

void handleFaultInjectionCommand() {
  if (Serial.available() <= 0) {
    return;
  }

  const char command = static_cast<char>(Serial.read());
  if (command == 'x' || command == 'X') {
    Serial.print("STALL_INJECTION duration_ms=");
    Serial.println(INJECTED_STALL_MS);
    if (INJECTED_STALL_MS > 0) {
      // Deliberate lesson-only fault injection. Its cost appears in the next
      // service-start gap. Restore the constant to zero after the experiment.
      delay(INJECTED_STALL_MS);
    }
  }
}

// ----------------------- Application orchestration --------------------

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  configureRgbLedPins();

  Serial.begin(SERIAL_BAUD);
  const unsigned long wait_started_at_ms = millis();
  while (!Serial &&
         (millis() - wait_started_at_ms < SERIAL_WAIT_TIMEOUT_MS)) {
    // Setup wait is bounded and occurs before timing observation begins.
  }

  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonState initial_button =
      readObservedButtonState();
  button.reset(initial_button, now_ms);
  press_model =
      giga_learning::makeInitialPressDurationModel(initial_button, now_ms);
  traffic_model = giga_learning::makeInitialController(now_ms);
  service_stats = giga_learning::makeServiceStats();
  transition_lateness_stats = giga_learning::makeLatenessStats();
  timing_window_started_at_ms = now_ms;
  applyTrafficOutput();

  Serial.println();
  Serial.println("Measured cooperative-loop budget started");
  Serial.print("TIMING_CONFIG gap_budget_us=");
  Serial.print(SERVICE_BUDGET.max_start_gap_us);
  Serial.print(" work_budget_us=");
  Serial.print(SERVICE_BUDGET.max_required_work_us);
  Serial.print(" transition_late_budget_ms=");
  Serial.print(MAX_TRANSITION_LATENESS_MS);
  Serial.print(" window_ms=");
  Serial.println(TIMING_WINDOW_MS);
  Serial.println("short press=request, long press=status, x=teaching stall");
  reportLiveStatus(service_stats, transition_lateness_stats);
}

void loop() {
  // This timestamp marks the service point whose start-to-start gap is the
  // cooperative responsiveness metric.
  const std::uint32_t service_start_us =
      static_cast<std::uint32_t>(micros());
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());

  const giga_learning::ButtonEvent button_event =
      button.update(readObservedButtonState(), now_ms);
  const giga_learning::PressDurationResult press_result =
      giga_learning::stepPressDuration(press_model, button_event, now_ms,
                                       PRESS_POLICY);
  press_model = press_result.next;

  const giga_learning::GestureRoute route =
      giga_learning::routeGesture(press_result.gesture);
  const giga_learning::StepResult traffic_result =
      giga_learning::stepTrafficController(traffic_model, route.traffic_event,
                                           now_ms, TRAFFIC_TIMING);
  traffic_model = traffic_result.next;

  if (traffic_result.transition != giga_learning::TransitionReason::None) {
    // Required physical output precedes the end timestamp and any diagnostics.
    applyTrafficOutput();
  }

  const std::uint32_t required_work_finished_us =
      static_cast<std::uint32_t>(micros());
  const giga_learning::ServiceObservation observation =
      giga_learning::observeService(service_stats, service_start_us,
                                    required_work_finished_us, SERVICE_BUDGET);
  service_stats = observation.next;
  recordTransitionTiming(traffic_result);

  const std::uint32_t elapsed_window_ms = static_cast<std::uint32_t>(
      now_ms - timing_window_started_at_ms);
  const bool window_complete = elapsed_window_ms >= TIMING_WINDOW_MS;
  giga_learning::ServiceStats completed_stats{};
  giga_learning::LatenessStats completed_lateness_stats{};
  std::uint32_t completed_window_id = 0;

  if (window_complete) {
    // Freeze and reset before printing. Retaining previous_start_us makes all
    // diagnostic cost below visible in the next window's first gap.
    completed_stats = service_stats;
    completed_lateness_stats = transition_lateness_stats;
    completed_window_id = timing_window_id;

    service_stats = giga_learning::beginNextServiceWindow(service_stats);
    transition_lateness_stats =
        giga_learning::beginNextLatenessWindow(transition_lateness_stats);
    ++timing_window_id;
    timing_window_started_at_ms = now_ms;
  }

  // Everything below is diagnostic or deliberate fault injection. Its time is
  // excluded from required-work duration but included in the next start gap.
  reportPressResult(press_result, now_ms);
  reportTrafficResult(traffic_result, now_ms);
  if (route.status_requested) {
    reportLiveStatus(window_complete ? completed_stats : service_stats,
                     window_complete ? completed_lateness_stats
                                     : transition_lateness_stats);
  }
  if (window_complete) {
    reportTimingResult(completed_window_id, elapsed_window_ms, completed_stats,
                       completed_lateness_stats);
  }
  handleFaultInjectionCommand();
}

// Lesson 05: debounced events and elapsed time drive an explicit application
// state machine. This is a learning model, not a safety-rated traffic signal.
// Wiring: D2 ---- normally-open button ---- GND

#include <Arduino.h>

#include "button_debouncer.h"
#include "traffic_controller.h"

constexpr uint8_t BUTTON_PIN = 2;
constexpr std::uint32_t DEBOUNCE_INTERVAL_MS = 25;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;
constexpr std::uint32_t HEARTBEAT_INTERVAL_MS = 1000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

constexpr giga_learning::TrafficTiming TRAFFIC_TIMING{2000, 4000};

giga_learning::ButtonDebouncer button(DEBOUNCE_INTERVAL_MS);
giga_learning::TrafficControllerModel traffic_model =
    giga_learning::makeInitialController(0);
std::uint32_t last_heartbeat_at_ms = 0;

// ---------------------------- Input adapter ---------------------------

giga_learning::ButtonState readObservedButtonState() {
  return digitalRead(BUTTON_PIN) == LOW
             ? giga_learning::ButtonState::Pressed
             : giga_learning::ButtonState::Released;
}

giga_learning::ControllerEvent controllerEventFrom(
    giga_learning::ButtonEvent button_event) {
  // A release is important to the debouncer but is not an application request.
  return button_event == giga_learning::ButtonEvent::Pressed
             ? giga_learning::ControllerEvent::PedestrianRequest
             : giga_learning::ControllerEvent::None;
}

// --------------------------- Output adapter ---------------------------

void configureRgbLedPins() {
  // Request the inactive level before and after each direction change. This
  // states startup intent; only a physical trace can validate transients.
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

void writeRgbIntent(const giga_learning::RgbIntent& intent) {
  // This is the only active-low conversion in the application output path.
  digitalWrite(LEDR, intent.red_on ? LED_ON : LED_OFF);
  digitalWrite(LEDG, intent.green_on ? LED_ON : LED_OFF);
  digitalWrite(LEDB, intent.blue_on ? LED_ON : LED_OFF);
}

void applyTrafficOutput() {
  writeRgbIntent(giga_learning::rgbIntentFor(traffic_model.state));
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

const char* transitionReasonName(giga_learning::TransitionReason reason) {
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

const char* faultReasonName(giga_learning::FaultReason reason) {
  switch (reason) {
    case giga_learning::FaultReason::None:
      return "NONE";
    case giga_learning::FaultReason::InvalidState:
      return "INVALID_STATE";
    case giga_learning::FaultReason::InvalidEvent:
      return "INVALID_EVENT";
  }
  return "INVALID_FAULT_REASON";
}

const char* buttonStateName(giga_learning::ButtonState state) {
  return state == giga_learning::ButtonState::Pressed ? "PRESSED" : "RELEASED";
}

void reportTransition(const giga_learning::StepResult& result,
                      std::uint32_t now_ms) {
  Serial.print("transition=");
  Serial.print(transitionReasonName(result.transition));
  Serial.print(" state=");
  Serial.print(trafficStateName(result.next.state));
  Serial.print(" at_ms=");
  Serial.print(now_ms);
  Serial.print(" late_ms=");
  Serial.print(result.transition_lateness_ms);
  Serial.print(" request_ignored=");
  Serial.println(result.request_ignored ? 1 : 0);

  if (result.next.state == giga_learning::TrafficState::Fault) {
    Serial.print("fault_reason=");
    Serial.println(faultReasonName(result.next.fault_reason));
  }
}

void reportIgnoredRequest() {
  Serial.print("request=");
  Serial.print(traffic_model.state == giga_learning::TrafficState::Fault
                   ? "IGNORED_FAULT"
                   : "IGNORED_BUSY");
  Serial.print(" state=");
  Serial.println(trafficStateName(traffic_model.state));
}

void reportStatus() {
  Serial.print("status state=");
  Serial.print(trafficStateName(traffic_model.state));
  Serial.print(" button=");
  Serial.print(buttonStateName(button.stableState()));
  Serial.print(" accepted=");
  Serial.print(traffic_model.accepted_request_count);
  Serial.print(" ignored=");
  Serial.print(traffic_model.ignored_request_count);
  Serial.print(" cycles=");
  Serial.println(traffic_model.completed_cycle_count);
}

void updateHeartbeat(std::uint32_t now_ms) {
  if (static_cast<std::uint32_t>(now_ms - last_heartbeat_at_ms) <
      HEARTBEAT_INTERVAL_MS) {
    return;
  }

  last_heartbeat_at_ms = now_ms;
  reportStatus();
}

// ----------------------- Application orchestration --------------------

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  configureRgbLedPins();

  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only.
  }
  delay(1000);
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  button.reset(readObservedButtonState(), now_ms);
  traffic_model = giga_learning::makeInitialController(now_ms);
  last_heartbeat_at_ms = now_ms;
  applyTrafficOutput();

  Serial.println();
  Serial.println("Traffic-light state machine started");
  Serial.println("green=go, yellow=warning, red=stopped, magenta=fault");
  reportStatus();
}

void loop() {
  // One clock sample gives input and policy a consistent view of this pass.
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonState observed_button =
      readObservedButtonState();
  const giga_learning::ButtonEvent button_event =
      button.update(observed_button, now_ms);
  const giga_learning::ControllerEvent controller_event =
      controllerEventFrom(button_event);

  const giga_learning::StepResult result = giga_learning::stepTrafficController(
      traffic_model, controller_event, now_ms, TRAFFIC_TIMING);
  traffic_model = result.next;

  if (result.transition != giga_learning::TransitionReason::None) {
    // Apply an already-decided hardware transition before potentially blocking
    // on diagnostic output.
    applyTrafficOutput();
    reportTransition(result, now_ms);
  } else if (result.request_ignored) {
    reportIgnoredRequest();
  }

  updateHeartbeat(now_ms);
}

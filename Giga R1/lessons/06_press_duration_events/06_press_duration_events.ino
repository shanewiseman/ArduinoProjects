// Lesson 06: compose debounced edges into short/long press-duration events.
// Wiring: D2 ---- normally-open button ---- GND

#include <Arduino.h>

#include "button_debouncer.h"
#include "press_duration.h"

constexpr uint8_t BUTTON_PIN = 2;
constexpr std::uint32_t DEBOUNCE_INTERVAL_MS = 25;
constexpr std::uint32_t LONG_PRESS_THRESHOLD_MS =
    giga_learning::TEACHING_LONG_PRESS_THRESHOLD_MS;
constexpr std::uint32_t HEARTBEAT_INTERVAL_MS = 2000;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

constexpr giga_learning::PressDurationPolicy PRESS_POLICY{
    LONG_PRESS_THRESHOLD_MS};

giga_learning::ButtonDebouncer button(DEBOUNCE_INTERVAL_MS);
giga_learning::PressDurationModel press_model =
    giga_learning::makeInitialPressDurationModel(
        giga_learning::ButtonState::Released, 0);
std::uint32_t last_heartbeat_at_ms = 0;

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

void writePressIntent(const giga_learning::PressRgbIntent& intent) {
  digitalWrite(LEDR, intent.red_on ? LED_ON : LED_OFF);
  digitalWrite(LEDG, intent.green_on ? LED_ON : LED_OFF);
  digitalWrite(LEDB, intent.blue_on ? LED_ON : LED_OFF);
}

void applyPressOutput() {
  writePressIntent(giga_learning::pressRgbIntentFor(press_model.state));
}

// -------------------------- Diagnostics adapter -----------------------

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

void reportPressTransition(const giga_learning::PressDurationResult& result,
                           std::uint32_t now_ms) {
  switch (result.transition) {
    case giga_learning::PressTransitionReason::None:
      return;
    case giga_learning::PressTransitionReason::PressStarted:
      Serial.print("press=STARTED at_ms=");
      Serial.println(now_ms);
      return;
    case giga_learning::PressTransitionReason::BootHoldReleased:
      Serial.print("press=ARMED_AFTER_BOOT_HOLD at_ms=");
      Serial.println(now_ms);
      return;
    case giga_learning::PressTransitionReason::GestureClassified:
      Serial.print("gesture=");
      Serial.print(gestureName(result.gesture));
      Serial.print(" duration_ms=");
      Serial.print(result.gesture_duration_ms);
      Serial.print(" short_count=");
      Serial.print(result.next.short_press_count);
      Serial.print(" long_count=");
      Serial.println(result.next.long_press_count);
      return;
    case giga_learning::PressTransitionReason::FaultEntered:
      Serial.print("press_tracker=FAULT reason=");
      Serial.println(pressFaultName(result.next.fault_reason));
      return;
  }
}

void reportStatus() {
  Serial.print("status press_state=");
  Serial.print(pressStateName(press_model.state));
  Serial.print(" short_count=");
  Serial.print(press_model.short_press_count);
  Serial.print(" long_count=");
  Serial.println(press_model.long_press_count);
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
  const unsigned long wait_started_at_ms = millis();
  while (!Serial &&
         (millis() - wait_started_at_ms < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only.
  }

  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonState initial_button =
      readObservedButtonState();
  button.reset(initial_button, now_ms);
  press_model =
      giga_learning::makeInitialPressDurationModel(initial_button, now_ms);
  last_heartbeat_at_ms = now_ms;
  applyPressOutput();

  Serial.println();
  Serial.println("Press-duration events started");
  Serial.print("long_press_threshold_ms=");
  Serial.println(LONG_PRESS_THRESHOLD_MS);
  Serial.println("green=ready, yellow=timing, red=release-to-arm, magenta=fault");
  reportStatus();
}

void loop() {
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonEvent button_event =
      button.update(readObservedButtonState(), now_ms);
  const giga_learning::PressDurationResult result =
      giga_learning::stepPressDuration(press_model, button_event, now_ms,
                                       PRESS_POLICY);
  press_model = result.next;

  if (result.transition != giga_learning::PressTransitionReason::None) {
    applyPressOutput();
    reportPressTransition(result, now_ms);
  }

  updateHeartbeat(now_ms);
}

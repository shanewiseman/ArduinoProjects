// Lesson 04: convert noisy raw samples into one Pressed/Released event.
// Wiring: D2 ---- normally-open button ---- GND

#include <Arduino.h>

#include "button_debouncer.h"

constexpr uint8_t BUTTON_PIN = 2;
constexpr std::uint32_t DEBOUNCE_INTERVAL_MS = 1000;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

giga_learning::ButtonDebouncer button(DEBOUNCE_INTERVAL_MS);

giga_learning::ButtonState readObservedButtonState() {
  // This adapter is the only place that converts active-low electricity into
  // the domain terms Pressed and Released.
  return digitalRead(BUTTON_PIN) == LOW
             ? giga_learning::ButtonState::Pressed
             : giga_learning::ButtonState::Released;
}

const char* buttonStateName(giga_learning::ButtonState state) {
  return state == giga_learning::ButtonState::Pressed ? "PRESSED" : "RELEASED";
}

void configurePressedLed() {
  // Request OFF both before and after enabling this active-low output.
  digitalWrite(LEDG, LED_OFF);
  pinMode(LEDG, OUTPUT);
  digitalWrite(LEDG, LED_OFF);
}

void writeStableButtonStateToLed(giga_learning::ButtonState state) {
  const bool pressed = state == giga_learning::ButtonState::Pressed;
  digitalWrite(LEDG, pressed ? LED_ON : LED_OFF);
}

void reportAcceptedEvent(giga_learning::ButtonEvent event,
                         std::uint32_t now_ms) {
  Serial.print("event=");
  Serial.print(event == giga_learning::ButtonEvent::Pressed ? "PRESSED"
                                                             : "RELEASED");
  Serial.print(" stable=");
  Serial.print(buttonStateName(button.stableState()));
  Serial.print(" at_ms=");
  Serial.println(now_ms);
}

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);
  configurePressedLed();

  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only.
  }
  delay(1000);
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonState initial_state = readObservedButtonState();
  button.reset(initial_state, now_ms);
  writeStableButtonStateToLed(initial_state);

  Serial.println();
  Serial.println("Debounced button started");
  Serial.print("initial stable=");
  Serial.println(buttonStateName(initial_state));
  Serial.print("required stable interval ms=");
  Serial.println(button.stableIntervalMs());
}

void loop() {
  const std::uint32_t now_ms = static_cast<std::uint32_t>(millis());
  const giga_learning::ButtonState observed_state = readObservedButtonState();
  const giga_learning::ButtonEvent event = button.update(observed_state, now_ms);

  if (event == giga_learning::ButtonEvent::None) {
    return;
  }

  writeStableButtonStateToLed(button.stableState());
  reportAcceptedEvent(event, now_ms);
}

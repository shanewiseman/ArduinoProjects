// Lesson 00: prove the source -> build -> upload -> hardware feedback loop.
// Hardware: Arduino GIGA R1 WiFi and a data-capable USB-C cable only.

#include <Arduino.h>

constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;
constexpr unsigned long COLOR_ON_TIME_MS = 500;
constexpr unsigned long DARK_TIME_MS = 150;

// The onboard RGB LED is common-anode, so its logic is active-low.
constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

void turnAllColorsOff() {
  digitalWrite(LEDR, LED_OFF);
  digitalWrite(LEDG, LED_OFF);
  digitalWrite(LEDB, LED_OFF);
}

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

void showOneColor(int pin, const char* name) {
  turnAllColorsOff();
  digitalWrite(pin, LED_ON);

  Serial.print("LED: ");
  Serial.println(name);

  // This delay is intentional. Lesson 01 exposes and removes the blocking.
  delay(COLOR_ON_TIME_MS);

  digitalWrite(pin, LED_OFF);
  delay(DARK_TIME_MS);
}

void setup() {
  configureRgbLedPins();

  Serial.begin(SERIAL_BAUD);

  // USB serial might not be connected. Bound the wait so the board still runs.
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Intentionally empty: setup waits, but never for more than two seconds.
  }

  Serial.println();
  Serial.println("GIGA R1 board checkout");
  Serial.println("Expected sequence: red -> green -> blue -> repeat");
}

void loop() {
  showOneColor(LEDR, "red");
  showOneColor(LEDG, "green");
  showOneColor(LEDB, "blue");
}

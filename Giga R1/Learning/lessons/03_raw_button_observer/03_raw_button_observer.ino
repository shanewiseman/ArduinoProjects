// Lesson 03: observe the raw electrical signal from a mechanical pushbutton.
// Wiring: D2 ---- normally-open button ---- GND

#include <Arduino.h>

constexpr uint8_t BUTTON_PIN = 2;
constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;

int previousRawLevel = HIGH;
unsigned long previousEdgeAtUs = 0;
uint32_t rawEdgeCount = 0;

bool rawLevelMeansPressed(int rawLevel) {
  // INPUT_PULLUP makes the circuit active-low: grounded means pressed.
  return rawLevel == LOW;
}

const char* rawLevelName(int rawLevel) {
  return (rawLevel == LOW) ? "LOW" : "HIGH";
}

const char* logicalStateName(bool pressed) {
  return pressed ? "PRESSED" : "RELEASED";
}

void printInitialState() {
  Serial.print("initial raw=");
  Serial.print(rawLevelName(previousRawLevel));
  Serial.print(" logical=");
  Serial.println(logicalStateName(rawLevelMeansPressed(previousRawLevel)));
}

void printRawEdge(int rawLevel, unsigned long elapsedSincePreviousEdgeUs) {
  Serial.print("edge=");
  Serial.print(rawEdgeCount);
  Serial.print(" raw=");
  Serial.print(rawLevelName(rawLevel));
  Serial.print(" logical=");
  Serial.print(logicalStateName(rawLevelMeansPressed(rawLevel)));
  Serial.print(" dt_us=");
  Serial.println(elapsedSincePreviousEdgeUs);
}

void setup() {
  pinMode(BUTTON_PIN, INPUT_PULLUP);

  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only.
  }
  delay(1000);
  previousRawLevel = digitalRead(BUTTON_PIN);
  previousEdgeAtUs = micros();

  Serial.println();
  Serial.println("Raw button observer");
  Serial.println("Wiring: D2 -> button -> GND");
  printInitialState();
}

void loop() {
  const int rawLevel = digitalRead(BUTTON_PIN);
  if (rawLevel == previousRawLevel) {
    return;
  }

  const unsigned long nowUs = micros();
  const unsigned long elapsedSincePreviousEdgeUs = nowUs - previousEdgeAtUs;

  previousRawLevel = rawLevel;
  previousEdgeAtUs = nowUs;
  ++rawEdgeCount;

  printRawEdge(rawLevel, elapsedSincePreviousEdgeUs);
}

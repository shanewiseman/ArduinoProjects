// Lesson 01: express time and color as state so loop() remains responsive.
// Hardware: Arduino GIGA R1 WiFi and a data-capable USB-C cable only.

#include <Arduino.h>

constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;
constexpr unsigned long COLOR_TIME_MS = 500;
constexpr unsigned long DARK_TIME_MS = 150;
constexpr unsigned long REPORT_INTERVAL_MS = 1000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

enum class Color : uint8_t {
  Red,
  Green,
  Blue
};

Color currentColor = Color::Red;
bool colorIsOn = true;
unsigned long phaseStartedAtMs = 0;
unsigned long lastReportAtMs = 0;
uint32_t loopPassesSinceReport = 0;


unsigned long time_off = 0;

void turnAllColorsOff() {
  digitalWrite(LEDR, LED_OFF);
  digitalWrite(LEDG, LED_OFF);
  digitalWrite(LEDB, LED_OFF);
}

void configureRgbLedPins() {
  // Request OFF both before and after enabling each active-low output.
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

void applyColorStateToHardware() {
  turnAllColorsOff();

  if (!colorIsOn) {
    return;
  }

  switch (currentColor) {
    case Color::Red:
      digitalWrite(LEDR, LED_ON);
      break;
    case Color::Green:
      digitalWrite(LEDG, LED_ON);
      break;
    case Color::Blue:
      digitalWrite(LEDB, LED_ON);
      break;
  }
}

const char* colorName(Color color) {
  switch (color) {
    case Color::Red:
      return "red";
    case Color::Green:
      return "green";
    case Color::Blue:
      return "blue";
  }

  return "invalid";  // Defensive fallback if state is ever corrupted.
}

const char* currentPhaseName() {
  return colorIsOn ? colorName(currentColor) : "dark";
}

Color nextColor(Color color) {
  switch (color) {
    case Color::Red:
      return Color::Green;
    case Color::Green:
      return Color::Blue;
    case Color::Blue:
      return Color::Red;
  }

  return Color::Red;
}

void updateColorTask(unsigned long nowMs) {
  const unsigned long elapsedMs = nowMs - phaseStartedAtMs;
  const unsigned long currentDurationMs =
      colorIsOn ? COLOR_TIME_MS : DARK_TIME_MS;

  if (elapsedMs < currentDurationMs) {
    return;
  }

  time_off = elapsedMs - currentDurationMs;


  if (colorIsOn) {
    colorIsOn = false;
  } else {
    currentColor = nextColor(currentColor);
    colorIsOn = true;
  }

  // Policy: start a full new phase now instead of rapidly catching up after a
  // long pause. A later scheduler lesson compares both policies.
  phaseStartedAtMs = nowMs;
  applyColorStateToHardware();

  Serial.print("phase: ");
  Serial.println(currentPhaseName());
}

void updateReportTask(unsigned long nowMs) {
  const unsigned long elapsedMs = nowMs - lastReportAtMs;
  if (elapsedMs < REPORT_INTERVAL_MS) {
    return;
  }

  Serial.print("loop passes in about 1 s: ");
  Serial.println(loopPassesSinceReport);
  Serial.println(elapsedMs - REPORT_INTERVAL_MS);
  Serial.println(time_off);

  loopPassesSinceReport = 0;
  lastReportAtMs = nowMs;

}

void setup() {
  configureRgbLedPins();

  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait only; normal loop behavior contains no delay().
  }

  phaseStartedAtMs = millis();
  lastReportAtMs = phaseStartedAtMs;
  applyColorStateToHardware();

  Serial.println();
  Serial.println("Nonblocking color task started");
}

void loop() {
  const unsigned long nowMs = millis();
  ++loopPassesSinceReport;

  updateColorTask(nowMs);
  updateReportTask(nowMs);
}

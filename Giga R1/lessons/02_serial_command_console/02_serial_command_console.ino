// Lesson 02: separate input, application policy, and hardware output.
// Commands over USB serial: r, g, b, w, o, ?, and s.

#include <Arduino.h>

constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_WAIT_TIMEOUT_MS = 2000;
constexpr unsigned long HEARTBEAT_INTERVAL_MS = 2000;

constexpr int LED_ON = LOW;
constexpr int LED_OFF = HIGH;

enum class LedColor : uint8_t {
  Off,
  Red,
  Green,
  Blue,
  White
};

LedColor requestedColor = LedColor::Off;
unsigned long lastHeartbeatAtMs = 0;
uint32_t acceptedCommandCount = 0;
uint32_t rejectedCommandCount = 0;

// --------------------------- Output adapter ---------------------------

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

void writeColorToHardware(LedColor color) {
  turnAllColorsOff();

  switch (color) {
    case LedColor::Off:
      break;
    case LedColor::Red:
      digitalWrite(LEDR, LED_ON);
      break;
    case LedColor::Green:
      digitalWrite(LEDG, LED_ON);
      break;
    case LedColor::Blue:
      digitalWrite(LEDB, LED_ON);
      break;
    case LedColor::White:
      digitalWrite(LEDR, LED_ON);
      digitalWrite(LEDG, LED_ON);
      digitalWrite(LEDB, LED_ON);
      break;
  }
}

const char* colorName(LedColor color) {
  switch (color) {
    case LedColor::Off:
      return "off";
    case LedColor::Red:
      return "red";
    case LedColor::Green:
      return "green";
    case LedColor::Blue:
      return "blue";
    case LedColor::White:
      return "white";
  }

  return "invalid";
}

// -------------------------- Application policy ------------------------

void setRequestedColor(LedColor color) {
  requestedColor = color;
  writeColorToHardware(requestedColor);

  Serial.print("color set to ");
  Serial.println(colorName(requestedColor));
}

void printStatus() {
  Serial.print("status color=");
  Serial.print(colorName(requestedColor));
  Serial.print(" accepted=");
  Serial.print(acceptedCommandCount);
  Serial.print(" rejected=");
  Serial.println(rejectedCommandCount);
}

void printHelp() {
  Serial.println("Commands:");
  Serial.println("  r red    g green    b blue");
  Serial.println("  w white  o off      s status");
  Serial.println("  ? help");
}

void handleCommand(char command) {
  switch (command) {
    case 'r':
    case 'R':
      ++acceptedCommandCount;
      setRequestedColor(LedColor::Red);
      return;
    case 'g':
    case 'G':
      ++acceptedCommandCount;
      setRequestedColor(LedColor::Green);
      return;
    case 'b':
    case 'B':
      ++acceptedCommandCount;
      setRequestedColor(LedColor::Blue);
      return;
    case 'w':
    case 'W':
      ++acceptedCommandCount;
      setRequestedColor(LedColor::White);
      return;
    case 'o':
    case 'O':
      ++acceptedCommandCount;
      setRequestedColor(LedColor::Off);
      return;
    case 's':
    case 'S':
      ++acceptedCommandCount;
      printStatus();
      return;
    case '?':
      ++acceptedCommandCount;
      printHelp();
      return;
    case '\r':
    case '\n':
    case ' ':
    case '\t':
      // Separators are ignored rather than counted as commands.
      return;
    default:
      ++rejectedCommandCount;
      Serial.print("unknown command: ");
      Serial.println(command);
      return;
  }
}

// ---------------------------- Input adapter ---------------------------

void pollSerialInput() {
  if (Serial.available() <= 0) {
    return;
  }

  // Consume one byte per loop pass. Input can never monopolize loop() forever.
  const char command = static_cast<char>(Serial.read());
  handleCommand(command);
}

// ----------------------------- Diagnostics ----------------------------

void updateHeartbeat(unsigned long nowMs) {
  if (nowMs - lastHeartbeatAtMs < HEARTBEAT_INTERVAL_MS) {
    return;
  }

  lastHeartbeatAtMs = nowMs;
  printStatus();
}

void setup() {
  configureRgbLedPins();
  writeColorToHardware(requestedColor);

  Serial.begin(SERIAL_BAUD);
  const unsigned long waitStartedAtMs = millis();
  while (!Serial && (millis() - waitStartedAtMs < SERIAL_WAIT_TIMEOUT_MS)) {
    // Bounded startup wait.
  }

  lastHeartbeatAtMs = millis();
  Serial.println();
  Serial.println("GIGA R1 command console ready");
  printHelp();
}

void loop() {
  pollSerialInput();
  updateHeartbeat(millis());
}

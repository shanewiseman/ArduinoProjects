/*
 * The SSD1680 initialization sequences and waveform lookup tables are adapted
 * from Waveshare's MIT-licensed epd2in9_V2 Arduino example. See
 * THIRD_PARTY_NOTICES.md for the copyright and license text.
 */

#include "epd2in9_v2.h"

#include <Arduino.h>
#include <SPI.h>

namespace {

constexpr uint8_t kBusyPin = 7;
constexpr uint8_t kResetPin = 8;
constexpr uint8_t kDataCommandPin = 9;
constexpr uint8_t kChipSelectPin = 10;

constexpr uint32_t kSpiClockHz = 2000000;
constexpr unsigned long kBusyAssertTimeoutMs = 1000;
constexpr unsigned long kCommandTimeoutMs = 3000;
constexpr unsigned long kRefreshTimeoutMs = 10000;

// The first 153 bytes are the SSD1680 LUT. The final six bytes configure
// EOPT, gate voltage, source voltages, and VCOM.
constexpr uint8_t kFullUpdateLut[] = {
    0x80, 0x66, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x40, 0x0, 0x0, 0x0,
    0x10, 0x66, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x20, 0x0, 0x0, 0x0,
    0x80, 0x66, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x40, 0x0, 0x0, 0x0,
    0x10, 0x66, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x20, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x14, 0x8, 0x0, 0x0, 0x0, 0x0, 0x1, 0xA, 0xA, 0x0, 0xA, 0xA,
    0x0, 0x1, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x14, 0x8, 0x0, 0x1,
    0x0, 0x0, 0x1, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x1, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x44, 0x44, 0x44, 0x44, 0x44, 0x44, 0x0, 0x0, 0x0, 0x22, 0x17,
    0x41, 0x0, 0x32, 0x36,
};

constexpr uint8_t kPartialUpdateLut[] = {
    0x0, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x80, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x40, 0x40, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x80, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0A, 0x0, 0x0, 0x0, 0x0, 0x0, 0x2, 0x1, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x1, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0, 0x0,
    0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x0, 0x0, 0x0, 0x22, 0x17,
    0x41, 0xB0, 0x32, 0x36,
};

static_assert(sizeof(kFullUpdateLut) == 159,
              "SSD1680 full LUT must contain 159 bytes");
static_assert(sizeof(kPartialUpdateLut) == 159,
              "SSD1680 partial LUT must contain 159 bytes");

SPISettings kDisplaySpiSettings(kSpiClockHz, MSBFIRST, SPI_MODE0);

}  // namespace

Epd2in9V2::Epd2in9V2()
    : lastError_(nullptr),
      initialized_(false),
      wiringTestResult_{false, LOW, LOW, LOW, false, 0, 0} {}

bool Epd2in9V2::begin() {
  lastError_ = nullptr;
  initialized_ = false;
  wiringTestResult_ = {false, LOW, LOW, LOW, false, 0, 0};

  pinMode(kChipSelectPin, OUTPUT);
  pinMode(kResetPin, OUTPUT);
  pinMode(kDataCommandPin, OUTPUT);
  digitalWrite(kChipSelectPin, HIGH);
  digitalWrite(kResetPin, HIGH);
  digitalWrite(kDataCommandPin, LOW);

  if (!testBusyLineDrive()) {
    return false;
  }

  SPI1.begin();
  hardwareReset();
  if (!waitUntilIdle(wiringTestResult_.busyIdleLevel, kCommandTimeoutMs)) {
    lastError_ = "SSD1680 did not become idle after hardware reset";
    return false;
  }

  sendCommand(0x12);  // Software reset.
  if (!waitUntilIdle(wiringTestResult_.busyIdleLevel, kCommandTimeoutMs)) {
    lastError_ = "SSD1680 did not become idle after software reset";
    return false;
  }

  sendCommand(0x01);  // Driver output control.
  sendData(0x27);
  sendData(0x01);
  sendData(0x00);

  sendCommand(0x11);  // Increment X, then increment Y.
  sendData(0x03);
  setMemoryArea();

  sendCommand(0x21);  // Display update control.
  sendData(0x00);
  sendData(0x80);
  setMemoryPointer();
  setLookupTableByHost(kFullUpdateLut);

  initialized_ = true;
  return true;
}

bool Epd2in9V2::display(const uint8_t* frameBuffer, Waveform waveform) {
  if (!initialized_) {
    lastError_ = "display driver is not initialized";
    return false;
  }
  if (frameBuffer == nullptr) {
    lastError_ = "framebuffer is null";
    return false;
  }

  lastError_ = nullptr;
  if (waveform == Waveform::Partial) {
    if (!preparePartialUpdate()) {
      return false;
    }
    setMemoryArea();
    setMemoryPointer();
    writeFrameBuffer(0x24, frameBuffer);
    return activateUpdate(0x0F);
  }

  setLookupTableByHost(kFullUpdateLut);
  setMemoryArea();
  setMemoryPointer();
  // Keep both SSD1680 image memories synchronized so the next partial update
  // has a known base image.
  writeFrameBuffer(0x24, frameBuffer);
  setMemoryPointer();
  writeFrameBuffer(0x26, frameBuffer);
  return activateUpdate(0xC7);
}

const char* Epd2in9V2::lastError() const {
  return lastError_ == nullptr ? "no error" : lastError_;
}

const Epd2in9V2::WiringTestResult& Epd2in9V2::wiringTestResult() const {
  return wiringTestResult_;
}

bool Epd2in9V2::testBusyLineDrive() {
  pinMode(kBusyPin, INPUT_PULLUP);
  delay(5);
  wiringTestResult_.busyWithPullUp = digitalRead(kBusyPin);
  pinMode(kBusyPin, INPUT_PULLDOWN);
  delay(5);
  wiringTestResult_.busyWithPullDown = digitalRead(kBusyPin);
  pinMode(kBusyPin, INPUT);
  delay(5);
  wiringTestResult_.busyIdleLevel = digitalRead(kBusyPin);
  wiringTestResult_.busyLineDriven =
      wiringTestResult_.busyWithPullUp ==
      wiringTestResult_.busyWithPullDown;

  if (!wiringTestResult_.busyLineDriven) {
    lastError_ =
        "BUSY follows internal pulls and appears disconnected or floating";
    return false;
  }
  return true;
}

void Epd2in9V2::hardwareReset() {
  digitalWrite(kResetPin, HIGH);
  delay(20);
  digitalWrite(kResetPin, LOW);
  delay(5);
  digitalWrite(kResetPin, HIGH);
  delay(20);
}

void Epd2in9V2::partialReset() {
  digitalWrite(kResetPin, LOW);
  delay(2);
  digitalWrite(kResetPin, HIGH);
  delay(2);
}

void Epd2in9V2::sendCommand(uint8_t command) {
  SPI1.beginTransaction(kDisplaySpiSettings);
  digitalWrite(kDataCommandPin, LOW);
  digitalWrite(kChipSelectPin, LOW);
  SPI1.transfer(command);
  digitalWrite(kChipSelectPin, HIGH);
  SPI1.endTransaction();
}

void Epd2in9V2::sendData(uint8_t value) {
  SPI1.beginTransaction(kDisplaySpiSettings);
  digitalWrite(kDataCommandPin, HIGH);
  digitalWrite(kChipSelectPin, LOW);
  SPI1.transfer(value);
  digitalWrite(kChipSelectPin, HIGH);
  SPI1.endTransaction();
}

void Epd2in9V2::sendData(const uint8_t* values, size_t count) {
  SPI1.beginTransaction(kDisplaySpiSettings);
  digitalWrite(kDataCommandPin, HIGH);
  digitalWrite(kChipSelectPin, LOW);
  for (size_t index = 0; index < count; ++index) {
    SPI1.transfer(values[index]);
  }
  digitalWrite(kChipSelectPin, HIGH);
  SPI1.endTransaction();
}

void Epd2in9V2::setMemoryArea() {
  sendCommand(0x44);
  sendData(0x00);
  sendData(0x0F);
  sendCommand(0x45);
  sendData(0x00);
  sendData(0x00);
  sendData(0x27);
  sendData(0x01);
}

void Epd2in9V2::setMemoryPointer() {
  sendCommand(0x4E);
  sendData(0x00);
  sendCommand(0x4F);
  sendData(0x00);
  sendData(0x00);
}

void Epd2in9V2::writeFrameBuffer(uint8_t command,
                                const uint8_t* frameBuffer) {
  sendCommand(command);
  sendData(frameBuffer, kFrameBufferBytes);
}

void Epd2in9V2::setLookupTable(const uint8_t* lookupTable) {
  sendCommand(0x32);
  sendData(lookupTable, 153);
}

void Epd2in9V2::setLookupTableByHost(const uint8_t* lookupTable) {
  setLookupTable(lookupTable);
  sendCommand(0x3F);
  sendData(lookupTable[153]);
  sendCommand(0x03);
  sendData(lookupTable[154]);
  sendCommand(0x04);
  sendData(lookupTable[155]);
  sendData(lookupTable[156]);
  sendData(lookupTable[157]);
  sendCommand(0x2C);
  sendData(lookupTable[158]);
}

bool Epd2in9V2::preparePartialUpdate() {
  partialReset();
  setLookupTable(kPartialUpdateLut);

  sendCommand(0x37);
  constexpr uint8_t kPartialOptions[10] = {
      0x00, 0x00, 0x00, 0x00, 0x00, 0x40, 0x00, 0x00, 0x00, 0x00,
  };
  sendData(kPartialOptions, sizeof(kPartialOptions));
  sendCommand(0x3C);
  sendData(0x80);
  return activateUpdate(0xC0);
}

bool Epd2in9V2::activateUpdate(uint8_t updateControl) {
  const int idleLevel = digitalRead(kBusyPin);
  sendCommand(0x22);
  sendData(updateControl);
  sendCommand(0x20);
  return waitForBusyCycle(idleLevel);
}

bool Epd2in9V2::waitUntilIdle(int idleLevel, unsigned long timeoutMs) {
  const unsigned long startedAtMs = millis();
  while (digitalRead(kBusyPin) != idleLevel) {
    if (timedOut(startedAtMs, timeoutMs)) {
      return false;
    }
    delay(5);
  }
  return true;
}

bool Epd2in9V2::waitForBusyCycle(int idleLevel) {
  const unsigned long assertionStartedAtMs = millis();
  while (digitalRead(kBusyPin) == idleLevel) {
    if (timedOut(assertionStartedAtMs, kBusyAssertTimeoutMs)) {
      lastError_ =
          "BUSY did not assert; check V2 selection, wiring, and SPI pins";
      return false;
    }
    delay(1);
  }
  wiringTestResult_.busyIdleLevel = idleLevel;
  wiringTestResult_.busyAssertDelayMs = millis() - assertionStartedAtMs;

  const unsigned long refreshStartedAtMs = millis();
  while (digitalRead(kBusyPin) != idleLevel) {
    if (timedOut(refreshStartedAtMs, kRefreshTimeoutMs)) {
      lastError_ =
          "BUSY did not return idle before the 10-second refresh timeout";
      return false;
    }
    delay(10);
  }
  wiringTestResult_.refreshCycleObserved = true;
  wiringTestResult_.busyActiveDurationMs = millis() - refreshStartedAtMs;
  return true;
}

bool Epd2in9V2::timedOut(unsigned long startedAtMs,
                        unsigned long timeoutMs) const {
  return millis() - startedAtMs >= timeoutMs;
}

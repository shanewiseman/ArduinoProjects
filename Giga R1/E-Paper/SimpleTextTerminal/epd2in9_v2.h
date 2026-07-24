#pragma once

#include <stddef.h>
#include <stdint.h>

class Epd2in9V2 {
 public:
  enum class Waveform {
    Full,
    Partial,
  };

  static constexpr size_t kFrameBufferBytes = 128U * 296U / 8U;

  struct WiringTestResult {
    bool busyLineDriven;
    int busyWithPullUp;
    int busyWithPullDown;
    int busyIdleLevel;
    bool refreshCycleObserved;
    unsigned long busyAssertDelayMs;
    unsigned long busyActiveDurationMs;
  };

  Epd2in9V2();

  bool begin();
  bool display(const uint8_t* frameBuffer, Waveform waveform);
  const char* lastError() const;
  const WiringTestResult& wiringTestResult() const;

 private:
  bool testBusyLineDrive();
  void hardwareReset();
  void partialReset();
  void sendCommand(uint8_t command);
  void sendData(uint8_t value);
  void sendData(const uint8_t* values, size_t count);
  void setMemoryArea();
  void setMemoryPointer();
  void writeFrameBuffer(uint8_t command, const uint8_t* frameBuffer);
  void setLookupTable(const uint8_t* lookupTable);
  void setLookupTableByHost(const uint8_t* lookupTable);
  bool preparePartialUpdate();
  bool activateUpdate(uint8_t updateControl);
  bool waitUntilIdle(int idleLevel, unsigned long timeoutMs);
  bool waitForBusyCycle(int idleLevel);
  bool timedOut(unsigned long startedAtMs, unsigned long timeoutMs) const;

  const char* lastError_;
  bool initialized_;
  WiringTestResult wiringTestResult_;
};

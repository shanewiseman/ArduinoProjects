#ifndef GIGA_SIGNAL_PORTS_H
#define GIGA_SIGNAL_PORTS_H

#include <cstdint>

#include <GigaSignalCore.h>

namespace giga_learning {

// Ports describe only the effects the application actually needs. Firmware
// adapters and host fakes implement the same contracts. The application owns
// references to these objects; they must outlive it.
class ClockPort {
 public:
  virtual ~ClockPort() = default;
  virtual std::uint32_t nowMicros() = 0;
};

class SignalSensorPort {
 public:
  virtual ~SignalSensorPort() = default;
  virtual ValidatedAdcSample readSample() = 0;
};

struct SignalOutputCommand {
  std::uint32_t pwm_code;
  std::uint32_t dac_code;
};

class SignalOutputPort {
 public:
  virtual ~SignalOutputPort() = default;

  // These functions mean that a command was issued. The Arduino analogWrite
  // API provides no acknowledgement that a physical level was achieved.
  virtual void applyCommand(const SignalOutputCommand& command) = 0;
  virtual void commandZero() = 0;
};

}  // namespace giga_learning

#endif

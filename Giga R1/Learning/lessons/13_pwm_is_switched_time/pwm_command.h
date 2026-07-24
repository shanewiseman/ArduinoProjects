#ifndef GIGA_LEARNING_PWM_COMMAND_H
#define GIGA_LEARNING_PWM_COMMAND_H

#include <cstdint>

namespace giga_learning {

enum class PwmCommandKind : std::uint8_t {
  DutyRequest,
  StatusRequest,
  HelpRequest,
  IgnoredLineEnding,
  Rejected
};

struct PwmCommand {
  PwmCommandKind kind;
  std::uint32_t requested_permille;
};

// Decode exactly one received byte. This function owns no counters and changes
// no output state; the sketch decides what each decoded intent may mutate.
PwmCommand decodePwmCommand(std::uint8_t received_byte);

}  // namespace giga_learning

#endif

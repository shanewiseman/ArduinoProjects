#ifndef GIGA_LEARNING_DAC_COMMAND_H
#define GIGA_LEARNING_DAC_COMMAND_H

#include <cstdint>

namespace giga_learning {

enum class DacCommandKind : std::uint8_t {
  LevelRequest,
  StatusRequest,
  HelpRequest,
  ReadbackRequest,
  IgnoredLineEnding,
  Rejected
};

struct DacCommand {
  DacCommandKind kind;
  std::uint32_t requested_permille;
};

// Decode exactly one received byte. This function owns no counters and changes
// no output or ADC state; the sketch decides what each intent may mutate.
DacCommand decodeDacCommand(std::uint8_t received_byte);

}  // namespace giga_learning

#endif

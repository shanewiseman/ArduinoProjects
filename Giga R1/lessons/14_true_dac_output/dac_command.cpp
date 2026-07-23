#include "dac_command.h"

namespace giga_learning {

DacCommand decodeDacCommand(std::uint8_t received_byte) {
  switch (received_byte) {
    case '0':
      return DacCommand{DacCommandKind::LevelRequest, 0U};
    case '1':
      return DacCommand{DacCommandKind::LevelRequest, 250U};
    case '2':
      return DacCommand{DacCommandKind::LevelRequest, 500U};
    case '3':
      return DacCommand{DacCommandKind::LevelRequest, 750U};
    case '4':
      return DacCommand{DacCommandKind::LevelRequest, 1000U};
    case 's':
      return DacCommand{DacCommandKind::StatusRequest, 0U};
    case '?':
      return DacCommand{DacCommandKind::HelpRequest, 0U};
    case 'r':
      return DacCommand{DacCommandKind::ReadbackRequest, 0U};
    case '\r':
    case '\n':
      return DacCommand{DacCommandKind::IgnoredLineEnding, 0U};
    default:
      return DacCommand{DacCommandKind::Rejected, 0U};
  }
}

}  // namespace giga_learning

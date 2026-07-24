#include "pwm_command.h"

namespace giga_learning {

PwmCommand decodePwmCommand(std::uint8_t received_byte) {
  switch (received_byte) {
    case '0':
      return PwmCommand{PwmCommandKind::DutyRequest, 0U};
    case '1':
      return PwmCommand{PwmCommandKind::DutyRequest, 250U};
    case '2':
      return PwmCommand{PwmCommandKind::DutyRequest, 500U};
    case '3':
      return PwmCommand{PwmCommandKind::DutyRequest, 750U};
    case '4':
      return PwmCommand{PwmCommandKind::DutyRequest, 1000U};
    case 's':
      return PwmCommand{PwmCommandKind::StatusRequest, 0U};
    case '?':
      return PwmCommand{PwmCommandKind::HelpRequest, 0U};
    case '\r':
    case '\n':
      return PwmCommand{PwmCommandKind::IgnoredLineEnding, 0U};
    default:
      return PwmCommand{PwmCommandKind::Rejected, 0U};
  }
}

}  // namespace giga_learning

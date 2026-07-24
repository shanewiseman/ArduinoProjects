#include "gesture_routing.h"

namespace giga_learning {

GestureRoute routeGesture(PressGesture gesture) noexcept {
  switch (gesture) {
    case PressGesture::None:
      return GestureRoute{ControllerEvent::None, false};
    case PressGesture::ShortPress:
      return GestureRoute{ControllerEvent::PedestrianRequest, false};
    case PressGesture::LongPress:
      return GestureRoute{ControllerEvent::None, true};
  }

  // Invalid gesture representations request no external effect.
  return GestureRoute{ControllerEvent::None, false};
}

}  // namespace giga_learning

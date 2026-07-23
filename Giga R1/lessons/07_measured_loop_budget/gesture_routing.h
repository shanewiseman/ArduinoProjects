#ifndef GIGA_LEARNING_GESTURE_ROUTING_H
#define GIGA_LEARNING_GESTURE_ROUTING_H

#include "press_duration.h"
#include "traffic_controller.h"

namespace giga_learning {

struct GestureRoute {
  ControllerEvent traffic_event;
  bool status_requested;
};

GestureRoute routeGesture(PressGesture gesture) noexcept;

}  // namespace giga_learning

#endif

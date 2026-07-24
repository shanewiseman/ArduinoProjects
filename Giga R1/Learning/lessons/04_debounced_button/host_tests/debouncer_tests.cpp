#include "../button_debouncer.h"

#include <cstdint>
#include <iostream>

using giga_learning::ButtonDebouncer;
using giga_learning::ButtonEvent;
using giga_learning::ButtonState;

namespace {

int failure_count = 0;

const char* eventName(ButtonEvent event) {
  switch (event) {
    case ButtonEvent::None:
      return "None";
    case ButtonEvent::Pressed:
      return "Pressed";
    case ButtonEvent::Released:
      return "Released";
  }
  return "invalid";
}

void expectEvent(ButtonEvent actual,
                 ButtonEvent expected,
                 const char* scenario) {
  if (actual == expected) {
    return;
  }

  ++failure_count;
  std::cerr << "FAIL: " << scenario << " expected=" << eventName(expected)
            << " actual=" << eventName(actual) << '\n';
}

void expectTrue(bool condition, const char* scenario) {
  if (condition) {
    return;
  }

  ++failure_count;
  std::cerr << "FAIL: " << scenario << '\n';
}

void testStableInputAndCleanPress() {
  ButtonDebouncer button(10);
  button.reset(ButtonState::Released, 0);

  expectTrue(button.isInitialized(), "reset marks debouncer initialized");
  expectTrue(button.stableIntervalMs() == 10,
             "configured stable interval is observable");
  expectTrue(button.stableState() == ButtonState::Released,
             "reset establishes the requested stable state");
  expectEvent(button.update(ButtonState::Released, 1), ButtonEvent::None,
              "stable released input emits nothing");
  expectEvent(button.update(ButtonState::Pressed, 5), ButtonEvent::None,
              "new press starts candidate interval");
  expectEvent(button.update(ButtonState::Pressed, 14), ButtonEvent::None,
              "press is not accepted before boundary");
  expectEvent(button.update(ButtonState::Pressed, 15), ButtonEvent::Pressed,
              "press is accepted at exact boundary");
  expectEvent(button.update(ButtonState::Pressed, 30), ButtonEvent::None,
              "held press does not emit duplicate event");
  expectTrue(button.stableState() == ButtonState::Pressed,
             "accepted press changes stable state");
}

void testBounceAndShortGlitch() {
  ButtonDebouncer button(10);
  button.reset(ButtonState::Released, 0);

  expectEvent(button.update(ButtonState::Pressed, 5), ButtonEvent::None,
              "first bouncing press sample");
  expectEvent(button.update(ButtonState::Released, 8), ButtonEvent::None,
              "return to stable state cancels candidate");
  expectEvent(button.update(ButtonState::Pressed, 11), ButtonEvent::None,
              "second press starts a fresh interval");
  expectEvent(button.update(ButtonState::Pressed, 20), ButtonEvent::None,
              "fresh interval is still short");
  expectEvent(button.update(ButtonState::Pressed, 21), ButtonEvent::Pressed,
              "only uninterrupted candidate interval is accepted");

  ButtonDebouncer glitch(10);
  glitch.reset(ButtonState::Released, 0);
  expectEvent(glitch.update(ButtonState::Pressed, 5), ButtonEvent::None,
              "short glitch starts pending press");
  expectEvent(glitch.update(ButtonState::Released, 12), ButtonEvent::None,
              "short glitch ends without event");
  expectTrue(glitch.stableState() == ButtonState::Released,
             "short glitch never changes stable state");
}

void testReleaseAndResetPolicy() {
  ButtonDebouncer button(10);
  button.reset(ButtonState::Pressed, 0);

  expectEvent(button.update(ButtonState::Released, 5), ButtonEvent::None,
              "release starts candidate interval");
  expectEvent(button.update(ButtonState::Pressed, 8), ButtonEvent::None,
              "release bounce returns to pressed");
  expectEvent(button.update(ButtonState::Released, 11), ButtonEvent::None,
              "fresh release candidate");
  expectEvent(button.update(ButtonState::Released, 21), ButtonEvent::Released,
              "release accepted after stable interval");

  button.reset(ButtonState::Pressed, 100);
  expectEvent(button.update(ButtonState::Pressed, 500), ButtonEvent::None,
              "reset to held state emits no phantom event");
}

void testResetCancelsPendingCandidate() {
  ButtonDebouncer button(10);
  button.reset(ButtonState::Released, 0);

  expectEvent(button.update(ButtonState::Pressed, 5), ButtonEvent::None,
              "pending press begins before reset");
  button.reset(ButtonState::Released, 8);
  expectTrue(button.stableState() == ButtonState::Released,
             "second reset replaces stable state");
  expectEvent(button.update(ButtonState::Pressed, 15), ButtonEvent::None,
              "post-reset press starts a fresh interval");
  expectEvent(button.update(ButtonState::Pressed, 24), ButtonEvent::None,
              "old pre-reset candidate time is not reused");
  expectEvent(button.update(ButtonState::Pressed, 25), ButtonEvent::Pressed,
              "fresh post-reset interval reaches boundary");
}

void testZeroIntervalAndPreResetPolicy() {
  ButtonDebouncer immediate(0);
  expectEvent(immediate.update(ButtonState::Pressed, 1), ButtonEvent::None,
              "pre-reset update is inert");
  expectTrue(!immediate.isInitialized(),
             "pre-reset update does not silently initialize");

  immediate.reset(ButtonState::Released, 1);
  expectEvent(immediate.update(ButtonState::Pressed, 2), ButtonEvent::Pressed,
              "zero interval accepts changed sample immediately");
  expectEvent(immediate.update(ButtonState::Released, 3), ButtonEvent::Released,
              "zero interval accepts reverse change immediately");
}

void testTimestampRollover() {
  ButtonDebouncer button(10);
  button.reset(ButtonState::Released, UINT32_C(0xFFFFFFF0));

  expectEvent(button.update(ButtonState::Pressed, UINT32_C(0xFFFFFFF8)),
              ButtonEvent::None, "candidate starts before rollover");
  expectEvent(button.update(ButtonState::Pressed, UINT32_C(0x00000001)),
              ButtonEvent::None, "nine elapsed milliseconds across rollover");
  expectEvent(button.update(ButtonState::Pressed, UINT32_C(0x00000002)),
              ButtonEvent::Pressed,
              "ten elapsed milliseconds across rollover");

  ButtonDebouncer release(10);
  release.reset(ButtonState::Pressed, UINT32_C(0xFFFFFFF0));
  expectEvent(release.update(ButtonState::Released, UINT32_C(0xFFFFFFF8)),
              ButtonEvent::None, "release candidate starts before rollover");
  expectEvent(release.update(ButtonState::Released, UINT32_C(0x00000002)),
              ButtonEvent::Released,
              "release interval reaches boundary across rollover");
}

}  // namespace

int main() {
  testStableInputAndCleanPress();
  testBounceAndShortGlitch();
  testReleaseAndResetPolicy();
  testResetCancelsPendingCandidate();
  testZeroIntervalAndPreResetPolicy();
  testTimestampRollover();

  if (failure_count != 0) {
    std::cerr << failure_count << " debounce test(s) failed\n";
    return 1;
  }

  std::cout << "All debounce tests passed\n";
  return 0;
}

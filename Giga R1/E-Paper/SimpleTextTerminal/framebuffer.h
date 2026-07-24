#pragma once

#include <stddef.h>
#include <stdint.h>

class TerminalBuffer;

class FrameBuffer {
 public:
  static constexpr int kPhysicalWidth = 128;
  static constexpr int kPhysicalHeight = 296;
  static constexpr int kLogicalWidth = 296;
  static constexpr int kLogicalHeight = 128;
  static constexpr size_t kByteCount =
      static_cast<size_t>(kPhysicalWidth) * kPhysicalHeight / 8;

  enum class LandscapeRotation {
    Degrees90,
    Degrees270,
  };

  explicit FrameBuffer(
      LandscapeRotation rotation = LandscapeRotation::Degrees270);

  void clearWhite();
  void setPixel(int x, int y, bool black);
  void drawCharacter(int cellX, int cellY, char value);
  void renderTerminal(const TerminalBuffer& terminal);

  const uint8_t* data() const;
  uint8_t* data();
  size_t size() const;

 private:
  LandscapeRotation rotation_;
  uint8_t pixels_[kByteCount];
};

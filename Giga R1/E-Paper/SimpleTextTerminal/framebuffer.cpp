#include "framebuffer.h"

#include <string.h>

#include "font_5x8.h"
#include "terminal_buffer.h"

namespace {

constexpr int kCellWidth = 7;
constexpr int kCellHeight = 12;
constexpr int kTerminalOriginX = 1;
constexpr int kTerminalOriginY = 4;
constexpr int kGlyphWidth = 5;
constexpr int kGlyphOutputHeight = 10;

}  // namespace

FrameBuffer::FrameBuffer(LandscapeRotation rotation) : rotation_(rotation) {
  clearWhite();
}

void FrameBuffer::clearWhite() {
  memset(pixels_, 0xFF, sizeof(pixels_));
}

void FrameBuffer::setPixel(int x, int y, bool black) {
  if (x < 0 || x >= kLogicalWidth || y < 0 || y >= kLogicalHeight) {
    return;
  }

  int physicalX = 0;
  int physicalY = 0;
  if (rotation_ == LandscapeRotation::Degrees270) {
    physicalX = kPhysicalWidth - 1 - y;
    physicalY = x;
  } else {
    physicalX = y;
    physicalY = kPhysicalHeight - 1 - x;
  }

  const size_t byteIndex =
      static_cast<size_t>(physicalY) * (kPhysicalWidth / 8) +
      static_cast<size_t>(physicalX / 8);
  const uint8_t mask = static_cast<uint8_t>(0x80U >> (physicalX & 0x07));

  if (black) {
    pixels_[byteIndex] &= static_cast<uint8_t>(~mask);
  } else {
    pixels_[byteIndex] |= mask;
  }
}

void FrameBuffer::drawCharacter(int cellX, int cellY, char value) {
  const uint8_t* glyph = font5x8Glyph(value);

  for (int outputY = 0; outputY < kGlyphOutputHeight; ++outputY) {
    const int sourceY = (outputY * 8) / kGlyphOutputHeight;
    for (int sourceX = 0; sourceX < kGlyphWidth; ++sourceX) {
      const bool black = (glyph[sourceX] & (1U << sourceY)) != 0;
      setPixel(cellX + 1 + sourceX, cellY + 1 + outputY, black);
    }
  }
}

void FrameBuffer::renderTerminal(const TerminalBuffer& terminal) {
  clearWhite();

  for (size_t row = 0; row < terminal.rowCount(); ++row) {
    const char* text = terminal.row(row);
    for (size_t column = 0;
         column < TerminalBuffer::kColumns && text[column] != '\0'; ++column) {
      drawCharacter(
          kTerminalOriginX + static_cast<int>(column) * kCellWidth,
          kTerminalOriginY + static_cast<int>(row) * kCellHeight,
          text[column]);
    }
  }
}

const uint8_t* FrameBuffer::data() const {
  return pixels_;
}

uint8_t* FrameBuffer::data() {
  return pixels_;
}

size_t FrameBuffer::size() const {
  return sizeof(pixels_);
}

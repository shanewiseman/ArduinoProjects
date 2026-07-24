#pragma once

#include <stdint.h>

// Returns five column bytes for a printable ASCII glyph. Bit 0 is the top row.
const uint8_t* font5x8Glyph(char value);

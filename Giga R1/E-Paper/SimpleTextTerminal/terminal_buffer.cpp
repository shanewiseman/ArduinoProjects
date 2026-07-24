#include "terminal_buffer.h"

#include <string.h>

TerminalBuffer::TerminalBuffer()
    : inputLength_(0),
      rowCount_(0),
      overflowReported_(false),
      ignoreNextLineFeed_(false) {
  memset(input_, 0, sizeof(input_));
  memset(rows_, 0, sizeof(rows_));
}

TerminalBuffer::InputResult TerminalBuffer::processByte(char value) {
  if (value == '\n' && ignoreNextLineFeed_) {
    ignoreNextLineFeed_ = false;
    return InputResult::None;
  }

  if (value == '\r' || value == '\n') {
    ignoreNextLineFeed_ = (value == '\r');
    submitLine();
    return InputResult::LineSubmitted;
  }

  ignoreNextLineFeed_ = false;

  if (value == '\b' || static_cast<unsigned char>(value) == 0x7F) {
    if (inputLength_ == 0) {
      return InputResult::None;
    }

    --inputLength_;
    input_[inputLength_] = '\0';
    return InputResult::CharacterRemoved;
  }

  const unsigned char byte = static_cast<unsigned char>(value);
  if (byte < 0x20 || byte > 0x7E) {
    return InputResult::None;
  }

  if (inputLength_ >= kColumns) {
    if (overflowReported_) {
      return InputResult::None;
    }

    overflowReported_ = true;
    return InputResult::OverflowStarted;
  }

  input_[inputLength_] = value;
  ++inputLength_;
  input_[inputLength_] = '\0';
  return InputResult::CharacterAccepted;
}

const char* TerminalBuffer::input() const {
  return input_;
}

size_t TerminalBuffer::inputLength() const {
  return inputLength_;
}

const char* TerminalBuffer::row(size_t index) const {
  if (index >= rowCount_) {
    return "";
  }

  return rows_[index];
}

size_t TerminalBuffer::rowCount() const {
  return rowCount_;
}

void TerminalBuffer::clearRows() {
  memset(rows_, 0, sizeof(rows_));
  rowCount_ = 0;
}

void TerminalBuffer::submitLine() {
  if (rowCount_ < kRows) {
    memcpy(rows_[rowCount_], input_, sizeof(rows_[rowCount_]));
    ++rowCount_;
  } else {
    // Preserve chronological top-to-bottom order. Once the display is full,
    // evict the oldest row, move the remaining rows up, and append at bottom.
    memmove(rows_[0], rows_[1], sizeof(rows_[0]) * (kRows - 1));
    memcpy(rows_[kRows - 1], input_, sizeof(rows_[kRows - 1]));
  }

  memset(input_, 0, sizeof(input_));
  inputLength_ = 0;
  overflowReported_ = false;
}

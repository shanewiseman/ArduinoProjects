#pragma once

#include <stddef.h>

class TerminalBuffer {
 public:
  static constexpr size_t kColumns = 42;
  static constexpr size_t kRows = 10;

  enum class InputResult {
    None,
    CharacterAccepted,
    CharacterRemoved,
    OverflowStarted,
    LineSubmitted,
  };

  TerminalBuffer();

  InputResult processByte(char value);

  const char* input() const;
  size_t inputLength() const;
  const char* row(size_t index) const;
  size_t rowCount() const;
  void clearRows();

 private:
  void submitLine();

  char input_[kColumns + 1];
  char rows_[kRows][kColumns + 1];
  size_t inputLength_;
  size_t rowCount_;
  bool overflowReported_;
  bool ignoreNextLineFeed_;
};

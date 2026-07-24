#include <stdint.h>

#include <cstdlib>
#include <cstring>
#include <iostream>

#include "framebuffer.h"
#include "refresh_policy.h"
#include "terminal_buffer.h"

namespace {

int failureCount = 0;

void expect(bool condition, const char* message) {
  if (condition) {
    return;
  }

  std::cerr << "FAIL: " << message << '\n';
  ++failureCount;
}

void submitText(TerminalBuffer& terminal, const char* text,
                char terminator = '\n') {
  while (*text != '\0') {
    terminal.processByte(*text);
    ++text;
  }
  terminal.processByte(terminator);
}

size_t blackBitCount(const FrameBuffer& frameBuffer) {
  size_t count = 0;
  for (size_t index = 0; index < frameBuffer.size(); ++index) {
    uint8_t value = static_cast<uint8_t>(~frameBuffer.data()[index]);
    while (value != 0) {
      count += value & 1U;
      value >>= 1U;
    }
  }
  return count;
}

void testInputLimitAndEditing() {
  TerminalBuffer terminal;
  for (size_t index = 0; index < TerminalBuffer::kColumns; ++index) {
    expect(terminal.processByte('a') ==
               TerminalBuffer::InputResult::CharacterAccepted,
           "characters through column 42 must be accepted");
  }

  expect(terminal.inputLength() == TerminalBuffer::kColumns,
         "input length must stop at 42");
  expect(terminal.processByte('x') ==
             TerminalBuffer::InputResult::OverflowStarted,
         "the first overflow character must report overflow");
  expect(terminal.processByte('y') == TerminalBuffer::InputResult::None,
         "later overflow characters must be silently discarded");
  expect(terminal.inputLength() == TerminalBuffer::kColumns,
         "discarded overflow must not change the retained line");

  expect(terminal.processByte('\b') ==
             TerminalBuffer::InputResult::CharacterRemoved,
         "backspace must remove a retained character");
  expect(terminal.inputLength() == TerminalBuffer::kColumns - 1,
         "backspace must shorten the input");
  expect(terminal.processByte('z') ==
             TerminalBuffer::InputResult::CharacterAccepted,
         "typing can continue after backspace");

  terminal.processByte('\n');
  expect(terminal.rowCount() == 1, "submitted input must create one row");
  expect(std::strlen(terminal.row(0)) == TerminalBuffer::kColumns,
         "the submitted row must contain exactly 42 characters");
  expect(terminal.row(0)[TerminalBuffer::kColumns - 1] == 'z',
         "the edited final character must be retained");
}

void testLineEndingsAndEmptyRows() {
  TerminalBuffer terminal;
  terminal.processByte('a');
  expect(terminal.processByte('\r') ==
             TerminalBuffer::InputResult::LineSubmitted,
         "carriage return must submit a line");
  expect(terminal.processByte('\n') == TerminalBuffer::InputResult::None,
         "LF after CR must not submit a second row");
  expect(terminal.rowCount() == 1, "CRLF must create exactly one row");
  expect(std::strcmp(terminal.row(0), "a") == 0,
         "CRLF submission must preserve the line");

  expect(terminal.processByte('\n') ==
             TerminalBuffer::InputResult::LineSubmitted,
         "a later LF must submit an empty row");
  expect(terminal.rowCount() == 2, "empty Enter must be stored");
  expect(std::strcmp(terminal.row(0), "a") == 0,
         "the first row must remain at the top");
  expect(std::strcmp(terminal.row(1), "") == 0,
         "the later blank row must be appended below it");
}

void testHistoryCapacityAndOrder() {
  TerminalBuffer terminal;
  const char* lines[] = {"0", "1", "2", "3", "4", "5",
                         "6", "7", "8", "9", "10"};
  for (const char* line : lines) {
    submitText(terminal, line);
  }

  expect(terminal.rowCount() == TerminalBuffer::kRows,
         "history must remain capped at ten rows");
  expect(std::strcmp(terminal.row(0), "1") == 0,
         "the oldest retained line must remain at the top");
  expect(std::strcmp(terminal.row(9), "10") == 0,
         "the newest submitted line must be appended at the bottom");
  expect(std::strcmp(terminal.row(0), "0") != 0,
         "the eleventh line must evict the original oldest row");
}

void testHistoryResetPreservesPendingInput() {
  TerminalBuffer terminal;
  submitText(terminal, "displayed");
  terminal.processByte('p');
  terminal.processByte('e');
  terminal.processByte('n');

  terminal.clearRows();
  expect(terminal.rowCount() == 0, "history reset must remove every row");
  expect(std::strcmp(terminal.input(), "pen") == 0,
         "history reset must preserve pending input");

  terminal.processByte('\n');
  expect(terminal.rowCount() == 1,
         "preserved pending input must remain submittable");
  expect(std::strcmp(terminal.row(0), "pen") == 0,
         "preserved input must become the first row on the new page");
}

void testFullAndPartialRefreshPolicies() {
  RefreshPolicy policy;
  policy.selectFull();
  expect(policy.onLineSubmitted(1) == RefreshAction::Full,
         "F mode must fully refresh every submitted line");
  expect(policy.onLineSubmitted(2) == RefreshAction::Full,
         "F mode scheduling must not depend on row count");

  policy.selectPartial(3);
  expect(policy.onLineSubmitted(1) == RefreshAction::Partial,
         "P mode line one must use partial refresh");
  expect(policy.onLineSubmitted(2) == RefreshAction::Partial,
         "P mode line two must use partial refresh");
  expect(policy.onLineSubmitted(3) == RefreshAction::Full,
         "P mode must clean at its configured interval");
  expect(policy.onLineSubmitted(4) == RefreshAction::Partial,
         "P mode counter must reset after full cleanup");
}

void testBatchedPageRefreshPolicy() {
  RefreshPolicy policy;
  policy.selectBatchedPages();

  for (size_t row = 1; row < RefreshPolicy::kBatchRows; ++row) {
    expect(policy.onLineSubmitted(row) == RefreshAction::None,
           "B mode must not refresh before row ten");
  }
  expect(policy.onLineSubmitted(RefreshPolicy::kBatchRows) ==
             RefreshAction::Partial,
         "B mode must partially refresh its first complete page");

  for (uint8_t page = 2;
       page < RefreshPolicy::kBatchedFullCleanupPages; ++page) {
    expect(policy.onLineSubmitted(RefreshPolicy::kBatchRows) ==
               RefreshAction::Partial,
           "B mode pages before page five must use partial refresh");
  }
  expect(policy.onLineSubmitted(RefreshPolicy::kBatchRows) ==
             RefreshAction::Full,
         "B mode page five must use full cleanup");
  expect(policy.onLineSubmitted(RefreshPolicy::kBatchRows) ==
             RefreshAction::Partial,
         "B mode page counter must reset after full cleanup");
}

void testBatchedPageFlushPolicy() {
  RefreshPolicy policy;
  policy.selectBatchedPages();

  expect(policy.flushBatchedPage(0) == RefreshAction::None,
         "Ctrl+L on an empty batch must not refresh");
  for (uint8_t page = 1;
       page < RefreshPolicy::kBatchedFullCleanupPages; ++page) {
    expect(policy.flushBatchedPage(3) == RefreshAction::Partial,
           "an early nonempty flush must count as a partial page");
  }
  expect(policy.flushBatchedPage(1) == RefreshAction::Full,
         "the fifth early flush must use full cleanup");

  policy.selectBatchedPages();
  expect(policy.flushBatchedPage(2) == RefreshAction::Partial,
         "reselecting B mode must reset its page counter");
}

void testIgnoredBytesAndDelete() {
  TerminalBuffer terminal;
  terminal.processByte('a');
  expect(terminal.processByte(static_cast<char>(0x01)) ==
             TerminalBuffer::InputResult::None,
         "non-printable control bytes must be ignored");
  expect(terminal.processByte(static_cast<char>(0x7F)) ==
             TerminalBuffer::InputResult::CharacterRemoved,
         "Delete must edit like Backspace");
  expect(terminal.inputLength() == 0, "Delete must remove the character");
}

void testFrameBufferRotationAndBounds() {
  FrameBuffer rotated270(FrameBuffer::LandscapeRotation::Degrees270);
  expect(rotated270.size() == 4736, "framebuffer must be 4,736 bytes");
  rotated270.setPixel(0, 0, true);
  expect(rotated270.data()[15] == 0xFE,
         "270-degree origin must map to physical pixel (127, 0)");

  FrameBuffer rotated90(FrameBuffer::LandscapeRotation::Degrees90);
  rotated90.setPixel(0, 0, true);
  expect(rotated90.data()[295 * 16] == 0x7F,
         "90-degree origin must map to physical pixel (0, 295)");

  uint8_t before[FrameBuffer::kByteCount];
  std::memcpy(before, rotated270.data(), sizeof(before));
  rotated270.setPixel(-1, 0, true);
  rotated270.setPixel(FrameBuffer::kLogicalWidth, 0, true);
  rotated270.setPixel(0, FrameBuffer::kLogicalHeight, true);
  expect(std::memcmp(before, rotated270.data(), sizeof(before)) == 0,
         "out-of-range pixels must not alter the framebuffer");
}

void testTerminalRendering() {
  TerminalBuffer terminal;
  submitText(terminal, "A");

  FrameBuffer frameBuffer;
  frameBuffer.renderTerminal(terminal);
  expect(blackBitCount(frameBuffer) > 0,
         "rendering a printable glyph must set black pixels");

  TerminalBuffer blankTerminal;
  blankTerminal.processByte('\n');
  frameBuffer.renderTerminal(blankTerminal);
  expect(blackBitCount(frameBuffer) == 0,
         "rendering a blank row must leave a white framebuffer");
}

}  // namespace

int main() {
  testInputLimitAndEditing();
  testLineEndingsAndEmptyRows();
  testHistoryCapacityAndOrder();
  testHistoryResetPreservesPendingInput();
  testFullAndPartialRefreshPolicies();
  testBatchedPageRefreshPolicy();
  testBatchedPageFlushPolicy();
  testIgnoredBytesAndDelete();
  testFrameBufferRotationAndBounds();
  testTerminalRendering();

  if (failureCount != 0) {
    std::cerr << failureCount << " test assertion(s) failed\n";
    return EXIT_FAILURE;
  }

  std::cout << "All SimpleTextTerminal host tests passed\n";
  return EXIT_SUCCESS;
}

#include <Arduino.h>

#include "epd2in9_v2.h"
#include "framebuffer.h"
#include "refresh_policy.h"
#include "terminal_buffer.h"

constexpr const char* DISPLAY_CONTROLLER_NAME = "V2 (SSD1680)";

constexpr unsigned long SERIAL_BAUD = 115200;
constexpr unsigned long SERIAL_CONNECTION_SETTLE_MS = 250;
constexpr uint16_t DEFAULT_PARTIAL_CLEANUP_INTERVAL = 10;
constexpr uint16_t MAX_PARTIAL_CLEANUP_INTERVAL = 255;
constexpr uint16_t DEFAULT_BATCH_PAGE_SECONDS = 5;
constexpr uint16_t MAX_BATCH_PAGE_SECONDS = 255;

// Change Degrees270 to Degrees90 if the terminal appears upside down.
constexpr FrameBuffer::LandscapeRotation DISPLAY_ROTATION =
    FrameBuffer::LandscapeRotation::Degrees270;

enum class ApplicationState {
  WaitingForSerial,
  SelectingRefreshMode,
  SelectingPartialCleanupInterval,
  SelectingBatchPageDuration,
  Ready,
  HoldingBatchedPage,
  Fault,
};

TerminalBuffer terminal;
FrameBuffer frameBuffer(DISPLAY_ROTATION);
Epd2in9V2 display;
RefreshPolicy refreshPolicy;

ApplicationState applicationState = ApplicationState::WaitingForSerial;
uint16_t partialCleanupInterval = DEFAULT_PARTIAL_CLEANUP_INTERVAL;
uint16_t batchPageDurationSeconds = DEFAULT_BATCH_PAGE_SECONDS;

char partialCleanupInput[4] = {};
uint8_t partialCleanupInputLength = 0;
bool partialCleanupInputInvalid = false;
char batchPageDurationInput[4] = {};
uint8_t batchPageDurationInputLength = 0;
bool batchPageDurationInputInvalid = false;
bool discardModeSelectionLineEnding = false;
bool serialConnectionDetected = false;
unsigned long serialConnectionDetectedAtMs = 0;
unsigned long batchedPageHoldStartedAtMs = 0;
bool ignoreNextLineFeedAfterConfiguration = false;
bool faultReported = false;
bool wiringReportPrinted = false;

const char* logicLevelName(int level) {
  return level == HIGH ? "HIGH" : "LOW";
}

void printWiringTestReport() {
  if (wiringReportPrinted) {
    return;
  }

  const Epd2in9V2::WiringTestResult& result = display.wiringTestResult();
  Serial.println();
  Serial.println("Startup wiring preflight:");
  Serial.print("  Display controller:    ");
  Serial.println(DISPLAY_CONTROLLER_NAME);
  Serial.print("  BUSY actively driven: ");
  Serial.println(result.busyLineDriven ? "PASS" : "FAIL");
  Serial.print("    with GIGA pull-up:   ");
  Serial.println(logicLevelName(result.busyWithPullUp));
  Serial.print("    with GIGA pull-down: ");
  Serial.println(logicLevelName(result.busyWithPullDown));
  Serial.println(
      "  SPI1/CS/DC/RST: configured (write-only; no electrical readback)");
  Serial.print("  Initial refresh BUSY cycle: ");
  if (result.refreshCycleObserved) {
    Serial.println("PASS");
    Serial.print("    idle level:          ");
    Serial.println(logicLevelName(result.busyIdleLevel));
    Serial.print("    assertion delay:     ");
    Serial.print(result.busyAssertDelayMs);
    Serial.println(" ms");
    Serial.print("    active duration:     ");
    Serial.print(result.busyActiveDurationMs);
    Serial.println(" ms");
  } else {
    Serial.println("FAIL");
  }

  wiringReportPrinted = true;
}

void printRefreshModePrompt() {
  printWiringTestReport();
  Serial.println();
  Serial.print("Waveshare 2.9-inch ");
  Serial.print(DISPLAY_CONTROLLER_NAME);
  Serial.println(" simple text terminal");
  Serial.println("Select a refresh mode (one key; Enter is optional):");
  Serial.println("  F = full refresh for every line (slowest, cleanest)");
  Serial.println("  P = partial refresh with a configurable cleanup interval");
  Serial.println(
      "  B = ten-line batched pages with configurable display duration");
  Serial.print("mode> ");
}

void printReadyPrompt() {
  Serial.print("ready (42 characters maximum)> ");
}

void enterFaultState() {
  applicationState = ApplicationState::Fault;
  faultReported = false;
}

void reportFaultIfPossible() {
  if (faultReported || !Serial) {
    return;
  }

  printWiringTestReport();
  Serial.println();
  Serial.print("DISPLAY FAULT: ");
  Serial.println(display.lastError());
  Serial.println("Check power and wiring, then reset the GIGA to retry.");
  faultReported = true;
}

void selectRefreshMode(RefreshMode selectedMode) {
  Serial.println();
  if (selectedMode == RefreshMode::Full) {
    refreshPolicy.selectFull();
    Serial.println("Full refresh selected.");
    applicationState = ApplicationState::Ready;
    Serial.println(
        "Enter a line and press Enter. New lines append from top to bottom.");
    printReadyPrompt();
  } else if (selectedMode == RefreshMode::PartialWithCleanup) {
    partialCleanupInput[0] = '\0';
    partialCleanupInputLength = 0;
    partialCleanupInputInvalid = false;
    applicationState = ApplicationState::SelectingPartialCleanupInterval;
    Serial.println("Partial refresh selected.");
    Serial.print("Full cleanup interval (1-255 lines, Enter = ");
    Serial.print(DEFAULT_PARTIAL_CLEANUP_INTERVAL);
    Serial.print(")> ");
  } else {
    batchPageDurationInput[0] = '\0';
    batchPageDurationInputLength = 0;
    batchPageDurationInputInvalid = false;
    applicationState = ApplicationState::SelectingBatchPageDuration;
    Serial.println("Batched page refresh selected.");
    Serial.print("Page display duration (1-");
    Serial.print(MAX_BATCH_PAGE_SECONDS);
    Serial.print(" seconds, Enter = ");
    Serial.print(DEFAULT_BATCH_PAGE_SECONDS);
    Serial.println(").");
    Serial.print("page-seconds> ");
  }
}

void processRefreshSelection(char value) {
  if (value == '\r' || value == '\n' || value == ' ' || value == '\t' ||
      value == '\b' || static_cast<unsigned char>(value) == 0x7F) {
    return;
  }

  Serial.write(static_cast<uint8_t>(value));
  discardModeSelectionLineEnding = true;
  if (value == 'F' || value == 'f') {
    selectRefreshMode(RefreshMode::Full);
    return;
  }
  if (value == 'P' || value == 'p') {
    selectRefreshMode(RefreshMode::PartialWithCleanup);
    return;
  }
  if (value == 'B' || value == 'b') {
    selectRefreshMode(RefreshMode::BatchedPages);
    return;
  }

  discardModeSelectionLineEnding = false;
  Serial.println();
  Serial.println("Invalid selection. Enter exactly F, P, or B.");
  Serial.print("mode> ");
}

bool consumeModeSelectionLineEnding(char value) {
  if (!discardModeSelectionLineEnding) {
    return false;
  }

  discardModeSelectionLineEnding = false;
  if (value == '\r') {
    ignoreNextLineFeedAfterConfiguration = true;
    return true;
  }
  return value == '\n';
}

void processPartialCleanupInterval(char value) {
  if (value == '\n' && ignoreNextLineFeedAfterConfiguration) {
    ignoreNextLineFeedAfterConfiguration = false;
    return;
  }
  if (consumeModeSelectionLineEnding(value)) {
    return;
  }

  if (value == '\r' || value == '\n') {
    ignoreNextLineFeedAfterConfiguration = (value == '\r');

    uint16_t selectedInterval = DEFAULT_PARTIAL_CLEANUP_INTERVAL;
    if (partialCleanupInputLength > 0 && !partialCleanupInputInvalid) {
      selectedInterval = 0;
      for (uint8_t index = 0; index < partialCleanupInputLength; ++index) {
        selectedInterval = static_cast<uint16_t>(
            selectedInterval * 10U +
            static_cast<uint16_t>(partialCleanupInput[index] - '0'));
      }
    }

    if (partialCleanupInputInvalid || selectedInterval == 0 ||
        selectedInterval > MAX_PARTIAL_CLEANUP_INTERVAL) {
      Serial.println();
      Serial.print("Invalid interval. Enter 1-");
      Serial.print(MAX_PARTIAL_CLEANUP_INTERVAL);
      Serial.print(", or press Enter for ");
      Serial.print(DEFAULT_PARTIAL_CLEANUP_INTERVAL);
      Serial.println(".");
      Serial.print("cleanup> ");
    } else {
      partialCleanupInterval = selectedInterval;
      refreshPolicy.selectPartial(partialCleanupInterval);
      applicationState = ApplicationState::Ready;
      Serial.println();
      Serial.print("Full cleanup every ");
      Serial.print(partialCleanupInterval);
      Serial.println(partialCleanupInterval == 1 ? " line." : " lines.");
      Serial.println(
          "Enter a line and press Enter. New lines append from top to bottom.");
      printReadyPrompt();
    }

    partialCleanupInput[0] = '\0';
    partialCleanupInputLength = 0;
    partialCleanupInputInvalid = false;
    return;
  }

  ignoreNextLineFeedAfterConfiguration = false;

  if (value == '\b' || static_cast<unsigned char>(value) == 0x7F) {
    if (partialCleanupInputLength > 0) {
      --partialCleanupInputLength;
      partialCleanupInput[partialCleanupInputLength] = '\0';
    }
    partialCleanupInputInvalid = false;
    return;
  }

  if (value == ' ' || value == '\t') {
    return;
  }

  if (value < '0' || value > '9' ||
      partialCleanupInputLength >= sizeof(partialCleanupInput) - 1) {
    partialCleanupInputInvalid = true;
    return;
  }

  partialCleanupInput[partialCleanupInputLength] = value;
  ++partialCleanupInputLength;
  partialCleanupInput[partialCleanupInputLength] = '\0';
}

void processBatchPageDuration(char value) {
  if (value == '\n' && ignoreNextLineFeedAfterConfiguration) {
    ignoreNextLineFeedAfterConfiguration = false;
    return;
  }
  if (consumeModeSelectionLineEnding(value)) {
    return;
  }

  if (value == '\r' || value == '\n') {
    ignoreNextLineFeedAfterConfiguration = (value == '\r');

    uint16_t selectedDuration = DEFAULT_BATCH_PAGE_SECONDS;
    if (batchPageDurationInputLength > 0 &&
        !batchPageDurationInputInvalid) {
      selectedDuration = 0;
      for (uint8_t index = 0; index < batchPageDurationInputLength; ++index) {
        selectedDuration = static_cast<uint16_t>(
            selectedDuration * 10U +
            static_cast<uint16_t>(batchPageDurationInput[index] - '0'));
      }
    }

    if (batchPageDurationInputInvalid || selectedDuration == 0 ||
        selectedDuration > MAX_BATCH_PAGE_SECONDS) {
      Serial.println();
      Serial.print("Invalid duration. Enter 1-");
      Serial.print(MAX_BATCH_PAGE_SECONDS);
      Serial.print(", or press Enter for ");
      Serial.print(DEFAULT_BATCH_PAGE_SECONDS);
      Serial.println(" seconds.");
      Serial.print("page-seconds> ");
    } else {
      batchPageDurationSeconds = selectedDuration;
      refreshPolicy.selectBatchedPages();
      terminal.clearRows();
      applicationState = ApplicationState::Ready;
      Serial.println();
      Serial.print("Each completed page will remain visible for at least ");
      Serial.print(batchPageDurationSeconds);
      Serial.println(batchPageDurationSeconds == 1 ? " second." :
                                                       " seconds.");
      Serial.println(
          "Ten submitted lines display together; Ctrl+L flushes a short page.");
      printReadyPrompt();
    }

    batchPageDurationInput[0] = '\0';
    batchPageDurationInputLength = 0;
    batchPageDurationInputInvalid = false;
    return;
  }

  ignoreNextLineFeedAfterConfiguration = false;

  if (value == '\b' || static_cast<unsigned char>(value) == 0x7F) {
    if (batchPageDurationInputLength > 0) {
      --batchPageDurationInputLength;
      batchPageDurationInput[batchPageDurationInputLength] = '\0';
    }
    batchPageDurationInputInvalid = false;
    return;
  }

  if (value == ' ' || value == '\t') {
    return;
  }

  if (value < '0' || value > '9' ||
      batchPageDurationInputLength >= sizeof(batchPageDurationInput) - 1) {
    batchPageDurationInputInvalid = true;
    return;
  }

  batchPageDurationInput[batchPageDurationInputLength] = value;
  ++batchPageDurationInputLength;
  batchPageDurationInput[batchPageDurationInputLength] = '\0';
}

Epd2in9V2::Waveform waveformForAction(RefreshAction action) {
  return action == RefreshAction::Full ? Epd2in9V2::Waveform::Full :
                                         Epd2in9V2::Waveform::Partial;
}

bool renderTerminal(RefreshAction action, bool batchedPage) {
  frameBuffer.renderTerminal(terminal);
  const Epd2in9V2::Waveform waveform = waveformForAction(action);

  Serial.println();
  Serial.print(batchedPage ? "refreshing page " : "refreshing ");
  Serial.println(waveform == Epd2in9V2::Waveform::Full ? "full..." :
                                                        "partial...");

  if (!display.display(frameBuffer.data(), waveform)) {
    enterFaultState();
    reportFaultIfPossible();
    return false;
  }

  return true;
}

void finishBatchedPage(RefreshAction action) {
  if (!renderTerminal(action, true)) {
    return;
  }

  terminal.clearRows();
  batchedPageHoldStartedAtMs = millis();
  applicationState = ApplicationState::HoldingBatchedPage;
  Serial.print("holding page for ");
  Serial.print(batchPageDurationSeconds);
  Serial.println(batchPageDurationSeconds == 1 ? " second..." : " seconds...");
}

void handleSubmittedLine() {
  const RefreshAction action =
      refreshPolicy.onLineSubmitted(terminal.rowCount());

  if (refreshPolicy.mode() == RefreshMode::BatchedPages) {
    if (action == RefreshAction::None) {
      Serial.println();
      Serial.print("buffered ");
      Serial.print(terminal.rowCount());
      Serial.print("/");
      Serial.println(RefreshPolicy::kBatchRows);
      printReadyPrompt();
    } else {
      finishBatchedPage(action);
    }
    return;
  }

  if (renderTerminal(action, false)) {
    printReadyPrompt();
  }
}

void flushBatchedPage() {
  const RefreshAction action =
      refreshPolicy.flushBatchedPage(terminal.rowCount());
  if (action == RefreshAction::None) {
    Serial.println();
    Serial.println("batch empty; nothing to flush");
    printReadyPrompt();
    return;
  }

  finishBatchedPage(action);
}

void processTerminalByte(char value) {
  if (value == '\n' && ignoreNextLineFeedAfterConfiguration) {
    ignoreNextLineFeedAfterConfiguration = false;
    return;
  }
  if (consumeModeSelectionLineEnding(value)) {
    return;
  }
  ignoreNextLineFeedAfterConfiguration = false;

  if (static_cast<unsigned char>(value) == 0x0C &&
      refreshPolicy.mode() == RefreshMode::BatchedPages) {
    flushBatchedPage();
    return;
  }

  const TerminalBuffer::InputResult result = terminal.processByte(value);
  switch (result) {
    case TerminalBuffer::InputResult::OverflowStarted:
      Serial.println();
      Serial.println(
          "warning: 42-character limit reached; extra input is ignored");
      break;
    case TerminalBuffer::InputResult::LineSubmitted:
      handleSubmittedLine();
      break;
    case TerminalBuffer::InputResult::None:
    case TerminalBuffer::InputResult::CharacterAccepted:
    case TerminalBuffer::InputResult::CharacterRemoved:
      break;
  }
}

void setup() {
  Serial.begin(SERIAL_BAUD);

  frameBuffer.clearWhite();
  if (!display.begin() ||
      !display.display(frameBuffer.data(), Epd2in9V2::Waveform::Full)) {
    enterFaultState();
  }
}

void loop() {
  if (applicationState == ApplicationState::Fault) {
    reportFaultIfPossible();
    return;
  }

  if (applicationState == ApplicationState::WaitingForSerial) {
    if (!Serial) {
      serialConnectionDetected = false;
      return;
    }

    // A host may briefly open the USB serial device while applying raw/no-echo
    // settings. Give it time to finish before printing anything, preventing
    // startup output from being echoed back into the mode selector.
    if (!serialConnectionDetected) {
      serialConnectionDetected = true;
      serialConnectionDetectedAtMs = millis();
      return;
    }

    if (millis() - serialConnectionDetectedAtMs < SERIAL_CONNECTION_SETTLE_MS) {
      return;
    }

    printRefreshModePrompt();
    applicationState = ApplicationState::SelectingRefreshMode;
  }

  if (applicationState == ApplicationState::HoldingBatchedPage) {
    const unsigned long holdDurationMs =
        static_cast<unsigned long>(batchPageDurationSeconds) * 1000UL;
    if (millis() - batchedPageHoldStartedAtMs < holdDurationMs) {
      return;
    }

    applicationState = ApplicationState::Ready;
    printReadyPrompt();
  }

  if (Serial.available() <= 0) {
    return;
  }

  // One byte per pass prevents a continuously filled serial buffer from
  // monopolizing loop().
  const char value = static_cast<char>(Serial.read());
  if (applicationState == ApplicationState::SelectingRefreshMode) {
    processRefreshSelection(value);
  } else if (
      applicationState == ApplicationState::SelectingPartialCleanupInterval) {
    processPartialCleanupInterval(value);
  } else if (
      applicationState == ApplicationState::SelectingBatchPageDuration) {
    processBatchPageDuration(value);
  } else if (applicationState == ApplicationState::Ready) {
    processTerminalByte(value);
  }
}

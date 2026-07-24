#pragma once

#include <stddef.h>
#include <stdint.h>

enum class RefreshMode {
  Full,
  PartialWithCleanup,
  BatchedPages,
};

enum class RefreshAction {
  None,
  Partial,
  Full,
};

class RefreshPolicy {
 public:
  static constexpr size_t kBatchRows = 10;
  static constexpr uint8_t kBatchedFullCleanupPages = 5;

  RefreshPolicy();

  void selectFull();
  void selectPartial(uint16_t cleanupInterval);
  void selectBatchedPages();

  RefreshAction onLineSubmitted(size_t bufferedRows);
  RefreshAction flushBatchedPage(size_t bufferedRows);

  RefreshMode mode() const;

 private:
  RefreshAction nextBatchedPageAction();

  RefreshMode mode_;
  uint16_t partialCleanupInterval_;
  uint16_t partialSubmissionsSinceFull_;
  uint8_t batchedPagesSinceFull_;
};

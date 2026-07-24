#include "refresh_policy.h"

RefreshPolicy::RefreshPolicy()
    : mode_(RefreshMode::Full),
      partialCleanupInterval_(1),
      partialSubmissionsSinceFull_(0),
      batchedPagesSinceFull_(0) {}

void RefreshPolicy::selectFull() {
  mode_ = RefreshMode::Full;
  partialSubmissionsSinceFull_ = 0;
  batchedPagesSinceFull_ = 0;
}

void RefreshPolicy::selectPartial(uint16_t cleanupInterval) {
  mode_ = RefreshMode::PartialWithCleanup;
  partialCleanupInterval_ = cleanupInterval == 0 ? 1 : cleanupInterval;
  partialSubmissionsSinceFull_ = 0;
  batchedPagesSinceFull_ = 0;
}

void RefreshPolicy::selectBatchedPages() {
  mode_ = RefreshMode::BatchedPages;
  partialSubmissionsSinceFull_ = 0;
  batchedPagesSinceFull_ = 0;
}

RefreshAction RefreshPolicy::onLineSubmitted(size_t bufferedRows) {
  if (mode_ == RefreshMode::Full) {
    return RefreshAction::Full;
  }

  if (mode_ == RefreshMode::PartialWithCleanup) {
    ++partialSubmissionsSinceFull_;
    if (partialSubmissionsSinceFull_ >= partialCleanupInterval_) {
      partialSubmissionsSinceFull_ = 0;
      return RefreshAction::Full;
    }
    return RefreshAction::Partial;
  }

  if (bufferedRows < kBatchRows) {
    return RefreshAction::None;
  }
  return nextBatchedPageAction();
}

RefreshAction RefreshPolicy::flushBatchedPage(size_t bufferedRows) {
  if (mode_ != RefreshMode::BatchedPages || bufferedRows == 0) {
    return RefreshAction::None;
  }
  return nextBatchedPageAction();
}

RefreshMode RefreshPolicy::mode() const {
  return mode_;
}

RefreshAction RefreshPolicy::nextBatchedPageAction() {
  ++batchedPagesSinceFull_;
  if (batchedPagesSinceFull_ >= kBatchedFullCleanupPages) {
    batchedPagesSinceFull_ = 0;
    return RefreshAction::Full;
  }
  return RefreshAction::Partial;
}

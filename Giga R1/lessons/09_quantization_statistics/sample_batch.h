#ifndef GIGA_LEARNING_SAMPLE_BATCH_H
#define GIGA_LEARNING_SAMPLE_BATCH_H

#include "adc_sample.h"

#include <cstdint>

namespace giga_learning {

constexpr std::uint32_t MAX_SAMPLE_BATCH_COUNT = 4096U;
constexpr std::uint32_t MAX_BATCH_SAMPLE_CODE = UINT16_MAX;

enum class SampleBatchState : std::uint8_t {
  Empty,
  Collecting,
  Complete,
  Fault
};

enum class SampleBatchFault : std::uint8_t {
  None,
  InvalidTargetCount,
  SampleBeforeStart,
  InvalidSample,
  SampleAfterComplete,
  InvalidModel
};

struct SampleBatch {
  // Fields stay visible so the state machine and host-side fault injections
  // are inspectable. Public operations validate their cross-field invariants
  // before advancing the model or exposing any numeric summary.
  SampleBatchState state;
  SampleBatchFault fault;
  std::uint32_t target_count;
  std::uint32_t count;
  std::uint32_t minimum_code;
  std::uint32_t maximum_code;
  std::uint64_t sum_codes;
  std::uint64_t sum_code_squares;
};

enum class SampleBatchSummaryStatus : std::uint8_t {
  Available,
  Empty,
  Incomplete,
  Fault
};

struct SampleBatchSummary {
  SampleBatchSummaryStatus status;
  SampleBatchFault fault;
  std::uint32_t count;
  std::uint32_t minimum_code;
  std::uint32_t maximum_code;
  std::uint32_t peak_to_peak_codes;
  double mean_code;
  double population_variance_codes_squared;
  double population_standard_deviation_codes;
};

SampleBatch makeEmptySampleBatch() noexcept;

// A valid target is 1..MAX_SAMPLE_BATCH_COUNT. Beginning a batch always
// creates a fresh value; it never carries statistics from an earlier batch.
SampleBatch beginSampleBatch(std::uint32_t target_count) noexcept;

// Reset deliberately returns to Empty. The prior value is accepted so the
// state replacement is explicit at the call site.
SampleBatch resetSampleBatch(const SampleBatch& current) noexcept;

// Observe exactly one already-validated sample. The first fault latches. A
// sample after Complete is a caller error rather than an implicit new batch.
SampleBatch observeSample(const SampleBatch& current,
                          const ValidatedAdcSample& sample) noexcept;

// Numeric summary fields are meaningful only when status is Available.
// Empty, incomplete, and faulted batches never produce partial statistics.
SampleBatchSummary summarizeSampleBatch(const SampleBatch& batch) noexcept;

}  // namespace giga_learning

#endif

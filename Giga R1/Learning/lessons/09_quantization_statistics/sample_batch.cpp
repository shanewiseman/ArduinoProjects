#include "sample_batch.h"

#include <cmath>
#include <cstdint>
#include <limits>

namespace giga_learning {
namespace {

constexpr std::uint64_t MAX_POSSIBLE_SUM =
    static_cast<std::uint64_t>(MAX_SAMPLE_BATCH_COUNT) *
    static_cast<std::uint64_t>(MAX_BATCH_SAMPLE_CODE);
constexpr std::uint64_t MAX_SAMPLE_CODE_SQUARED =
    static_cast<std::uint64_t>(MAX_BATCH_SAMPLE_CODE) *
    static_cast<std::uint64_t>(MAX_BATCH_SAMPLE_CODE);
constexpr std::uint64_t MAX_POSSIBLE_SUM_OF_SQUARES =
    static_cast<std::uint64_t>(MAX_SAMPLE_BATCH_COUNT) *
    MAX_SAMPLE_CODE_SQUARED;

static_assert(
    static_cast<std::uint64_t>(MAX_SAMPLE_BATCH_COUNT) <=
        std::numeric_limits<std::uint64_t>::max() /
            static_cast<std::uint64_t>(MAX_BATCH_SAMPLE_CODE),
    "the configured batch sum must fit in uint64_t");
static_assert(
    static_cast<std::uint64_t>(MAX_SAMPLE_BATCH_COUNT) <=
        std::numeric_limits<std::uint64_t>::max() /
            MAX_SAMPLE_CODE_SQUARED,
    "the configured squared sum must fit in uint64_t");

static_assert(MAX_POSSIBLE_SUM == UINT64_C(268431360),
              "update the documented maximum sum when limits change");
static_assert(MAX_POSSIBLE_SUM_OF_SQUARES == UINT64_C(17591649177600),
              "update the documented maximum squared sum when limits change");
static_assert(
    MAX_POSSIBLE_SUM <=
        std::numeric_limits<std::uint64_t>::max() / MAX_POSSIBLE_SUM,
    "squaring the maximum possible sum must fit in uint64_t");
static_assert(
    MAX_POSSIBLE_SUM_OF_SQUARES <=
        std::numeric_limits<std::uint64_t>::max() /
            static_cast<std::uint64_t>(MAX_SAMPLE_BATCH_COUNT),
    "count times the maximum squared sum must fit in uint64_t");

SampleBatch faulted(const SampleBatch& current,
                    SampleBatchFault fault) noexcept {
  SampleBatch next = current;
  next.state = SampleBatchState::Fault;
  next.fault = fault;
  return next;
}

SampleBatchSummary unavailableSummary(SampleBatchSummaryStatus status,
                                      SampleBatchFault fault,
                                      std::uint32_t count) noexcept {
  return SampleBatchSummary{
      status, fault, count, 0U, 0U, 0U, 0.0, 0.0, 0.0};
}

bool hasValidTarget(std::uint32_t target_count) noexcept {
  return target_count >= 1U && target_count <= MAX_SAMPLE_BATCH_COUNT;
}

bool hasCanonicalStatistics(const SampleBatch& batch) noexcept {
  if (batch.count == 0U) {
    return batch.minimum_code == 0U && batch.maximum_code == 0U &&
           batch.sum_codes == 0U && batch.sum_code_squares == 0U;
  }

  if (batch.count > MAX_SAMPLE_BATCH_COUNT ||
      batch.minimum_code > batch.maximum_code ||
      batch.maximum_code > MAX_BATCH_SAMPLE_CODE) {
    return false;
  }

  const std::uint64_t count = static_cast<std::uint64_t>(batch.count);
  const std::uint64_t minimum =
      static_cast<std::uint64_t>(batch.minimum_code);
  const std::uint64_t maximum =
      static_cast<std::uint64_t>(batch.maximum_code);
  const std::uint64_t minimum_squared = minimum * minimum;
  const std::uint64_t maximum_squared = maximum * maximum;

  // Minimum and maximum are observed values, not merely advertised bounds.
  // For one sample every aggregate is exact. For two or more samples, reserve
  // one observation for each extreme and bound all remaining observations.
  std::uint64_t minimum_possible_sum = minimum;
  std::uint64_t maximum_possible_sum = maximum;
  std::uint64_t minimum_possible_sum_of_squares = minimum_squared;
  std::uint64_t maximum_possible_sum_of_squares = maximum_squared;
  if (batch.count == 1U) {
    if (minimum != maximum) {
      return false;
    }
  } else {
    const std::uint64_t remaining = count - UINT64_C(2);
    minimum_possible_sum = minimum + maximum + (remaining * minimum);
    maximum_possible_sum = minimum + maximum + (remaining * maximum);
    minimum_possible_sum_of_squares =
        minimum_squared + maximum_squared + (remaining * minimum_squared);
    maximum_possible_sum_of_squares =
        minimum_squared + maximum_squared + (remaining * maximum_squared);
  }

  if (batch.sum_codes < minimum_possible_sum ||
      batch.sum_codes > maximum_possible_sum ||
      batch.sum_code_squares < minimum_possible_sum_of_squares ||
      batch.sum_code_squares > maximum_possible_sum_of_squares) {
    return false;
  }

  // Every real sequence satisfies count * sum(x^2) >= sum(x)^2. The static
  // assertions above prove both sides fit for the public limits.
  const std::uint64_t square_of_sum = batch.sum_codes * batch.sum_codes;
  const std::uint64_t count_times_sum_of_squares =
      count * batch.sum_code_squares;
  return count_times_sum_of_squares >= square_of_sum;
}

bool hasValidCollectingModel(const SampleBatch& batch) noexcept {
  return hasValidTarget(batch.target_count) &&
         batch.count < batch.target_count &&
         batch.fault == SampleBatchFault::None &&
         hasCanonicalStatistics(batch);
}

bool hasValidCompleteModel(const SampleBatch& batch) noexcept {
  return hasValidTarget(batch.target_count) &&
         batch.count == batch.target_count &&
         batch.fault == SampleBatchFault::None &&
         hasCanonicalStatistics(batch);
}

bool hasValidEmptyModel(const SampleBatch& batch) noexcept {
  return batch.fault == SampleBatchFault::None && batch.target_count == 0U &&
         batch.count == 0U && hasCanonicalStatistics(batch);
}

bool hasValidFaultModel(const SampleBatch& batch) noexcept {
  switch (batch.fault) {
    case SampleBatchFault::InvalidTargetCount:
      return !hasValidTarget(batch.target_count) && batch.count == 0U &&
             hasCanonicalStatistics(batch);

    case SampleBatchFault::SampleBeforeStart:
      return batch.target_count == 0U && batch.count == 0U &&
             hasCanonicalStatistics(batch);

    case SampleBatchFault::InvalidSample:
      return hasValidTarget(batch.target_count) &&
             batch.count < batch.target_count &&
             hasCanonicalStatistics(batch);

    case SampleBatchFault::SampleAfterComplete:
      return hasValidTarget(batch.target_count) &&
             batch.count == batch.target_count &&
             hasCanonicalStatistics(batch);

    // InvalidModel deliberately encloses the model that failed validation, so
    // its remaining fields are evidence and are not required to be coherent.
    case SampleBatchFault::InvalidModel:
      return true;

    case SampleBatchFault::None:
    default:
      return false;
  }
}

}  // namespace

SampleBatch makeEmptySampleBatch() noexcept {
  return SampleBatch{SampleBatchState::Empty,
                     SampleBatchFault::None,
                     0U,
                     0U,
                     0U,
                     0U,
                     0U,
                     0U};
}

SampleBatch beginSampleBatch(std::uint32_t target_count) noexcept {
  if (target_count < 1U || target_count > MAX_SAMPLE_BATCH_COUNT) {
    SampleBatch invalid = makeEmptySampleBatch();
    invalid.state = SampleBatchState::Fault;
    invalid.fault = SampleBatchFault::InvalidTargetCount;
    invalid.target_count = target_count;
    return invalid;
  }

  SampleBatch batch = makeEmptySampleBatch();
  batch.state = SampleBatchState::Collecting;
  batch.target_count = target_count;
  return batch;
}

SampleBatch resetSampleBatch(const SampleBatch&) noexcept {
  return makeEmptySampleBatch();
}

SampleBatch observeSample(const SampleBatch& current,
                          const ValidatedAdcSample& sample) noexcept {
  switch (current.state) {
    case SampleBatchState::Empty:
      if (!hasValidEmptyModel(current)) {
        return faulted(current, SampleBatchFault::InvalidModel);
      }
      return faulted(current, SampleBatchFault::SampleBeforeStart);

    case SampleBatchState::Complete:
      if (!hasValidCompleteModel(current)) {
        return faulted(current, SampleBatchFault::InvalidModel);
      }
      return faulted(current, SampleBatchFault::SampleAfterComplete);

    case SampleBatchState::Fault:
      if (hasValidFaultModel(current)) {
        return current;
      }
      return faulted(current, SampleBatchFault::InvalidModel);

    case SampleBatchState::Collecting:
      break;

    default:
      return faulted(current, SampleBatchFault::InvalidModel);
  }

  if (!hasValidCollectingModel(current)) {
    return faulted(current, SampleBatchFault::InvalidModel);
  }

  if (sample.status != AdcSampleStatus::Valid || sample.raw_code < 0 ||
      static_cast<std::uint32_t>(sample.raw_code) > MAX_BATCH_SAMPLE_CODE) {
    return faulted(current, SampleBatchFault::InvalidSample);
  }

  SampleBatch next = current;
  if (next.count == 0U) {
    next.minimum_code = static_cast<std::uint32_t>(sample.raw_code);
    next.maximum_code = static_cast<std::uint32_t>(sample.raw_code);
  } else {
    if (static_cast<std::uint32_t>(sample.raw_code) < next.minimum_code) {
      next.minimum_code = static_cast<std::uint32_t>(sample.raw_code);
    }
    if (static_cast<std::uint32_t>(sample.raw_code) > next.maximum_code) {
      next.maximum_code = static_cast<std::uint32_t>(sample.raw_code);
    }
  }

  const std::uint64_t code = static_cast<std::uint64_t>(sample.raw_code);
  next.sum_codes += code;
  next.sum_code_squares += code * code;
  ++next.count;

  if (next.count == next.target_count) {
    next.state = SampleBatchState::Complete;
  }

  return next;
}

SampleBatchSummary summarizeSampleBatch(const SampleBatch& batch) noexcept {
  switch (batch.state) {
    case SampleBatchState::Empty:
      if (!hasValidEmptyModel(batch)) {
        return unavailableSummary(SampleBatchSummaryStatus::Fault,
                                  SampleBatchFault::InvalidModel,
                                  batch.count);
      }
      return unavailableSummary(SampleBatchSummaryStatus::Empty,
                                SampleBatchFault::None,
                                batch.count);

    case SampleBatchState::Collecting:
      if (!hasValidCollectingModel(batch)) {
        return unavailableSummary(SampleBatchSummaryStatus::Fault,
                                  SampleBatchFault::InvalidModel,
                                  batch.count);
      }
      return unavailableSummary(SampleBatchSummaryStatus::Incomplete,
                                SampleBatchFault::None,
                                batch.count);

    case SampleBatchState::Fault:
      if (!hasValidFaultModel(batch)) {
        return unavailableSummary(SampleBatchSummaryStatus::Fault,
                                  SampleBatchFault::InvalidModel,
                                  batch.count);
      }
      return unavailableSummary(SampleBatchSummaryStatus::Fault,
                                batch.fault,
                                batch.count);

    case SampleBatchState::Complete:
      break;

    default:
      return unavailableSummary(SampleBatchSummaryStatus::Fault,
                                SampleBatchFault::InvalidModel,
                                batch.count);
  }

  if (!hasValidCompleteModel(batch)) {
    return unavailableSummary(SampleBatchSummaryStatus::Fault,
                              SampleBatchFault::InvalidModel,
                              batch.count);
  }

  const double count = static_cast<double>(batch.count);
  const double mean = static_cast<double>(batch.sum_codes) / count;
  const double mean_square =
      static_cast<double>(batch.sum_code_squares) / count;
  double population_variance = mean_square - (mean * mean);

  // Exact constant sequences have zero variance. Floating subtraction can
  // produce a tiny negative value, which is roundoff rather than evidence.
  if (population_variance < 0.0) {
    population_variance = 0.0;
  }

  return SampleBatchSummary{
      SampleBatchSummaryStatus::Available,
      SampleBatchFault::None,
      batch.count,
      batch.minimum_code,
      batch.maximum_code,
      batch.maximum_code - batch.minimum_code,
      mean,
      population_variance,
      std::sqrt(population_variance)};
}

}  // namespace giga_learning

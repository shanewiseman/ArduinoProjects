#include "../adc_sample.h"
#include "../sample_batch.h"

#include <cmath>
#include <cstdint>
#include <iostream>

using giga_learning::AdcSampleStatus;
using giga_learning::ValidatedAdcSample;
using giga_learning::MAX_BATCH_SAMPLE_CODE;
using giga_learning::MAX_SAMPLE_BATCH_COUNT;
using giga_learning::SampleBatch;
using giga_learning::SampleBatchFault;
using giga_learning::SampleBatchState;
using giga_learning::SampleBatchSummary;
using giga_learning::SampleBatchSummaryStatus;
using giga_learning::beginSampleBatch;
using giga_learning::makeEmptySampleBatch;
using giga_learning::observeSample;
using giga_learning::resetSampleBatch;
using giga_learning::summarizeSampleBatch;
using giga_learning::validateAdcSample;

namespace {

int failure_count = 0;

void check(bool condition,
           const char* expression,
           const char* test_name,
           int line) {
  if (condition) {
    return;
  }

  ++failure_count;
  std::cerr << "FAIL: " << test_name << " line=" << line
            << " check=" << expression << '\n';
}

#define CHECK(test_name, expression) \
  check((expression), #expression, (test_name), __LINE__)

bool nearlyEqual(double actual, double expected, double tolerance = 1e-12) {
  return std::fabs(actual - expected) <= tolerance;
}

ValidatedAdcSample validSample(std::uint32_t code) {
  return ValidatedAdcSample{
      static_cast<int>(code), AdcSampleStatus::Valid};
}

void expectInvalidModel(const char* test, const SampleBatch& mutated) {
  const SampleBatch after_observation =
      observeSample(mutated, validSample(1U));
  CHECK(test, after_observation.state == SampleBatchState::Fault);
  CHECK(test,
        after_observation.fault == SampleBatchFault::InvalidModel);

  const SampleBatchSummary summary = summarizeSampleBatch(mutated);
  CHECK(test, summary.status == SampleBatchSummaryStatus::Fault);
  CHECK(test, summary.fault == SampleBatchFault::InvalidModel);
  CHECK(test, summary.minimum_code == 0U);
  CHECK(test, summary.maximum_code == 0U);
  CHECK(test, summary.mean_code == 0.0);
}

void testValidatorRejectsBadResolution() {
  const char* test = "validator rejects resolutions outside 1 through 16";

  ValidatedAdcSample actual = validateAdcSample(0, 0);
  CHECK(test, actual.status == AdcSampleStatus::InvalidResolution);
  CHECK(test, actual.raw_code == 0);

  actual = validateAdcSample(0, 17);
  CHECK(test, actual.status == AdcSampleStatus::InvalidResolution);
  CHECK(test, actual.raw_code == 0);

  // Configuration validation has precedence over interpreting a raw failure.
  actual = validateAdcSample(-1, 17);
  CHECK(test, actual.status == AdcSampleStatus::InvalidResolution);
  CHECK(test, actual.raw_code == -1);
}

void testValidatorRejectsReadFailure() {
  const char* test = "negative Arduino readings are read errors";
  const ValidatedAdcSample actual = validateAdcSample(-1, 12);

  CHECK(test, actual.status == AdcSampleStatus::ReadError);
  CHECK(test, actual.raw_code == -1);
}

void testValidatorAcceptsEndpointsAndRejectsOnePastMaximum() {
  const char* twelve_bit_test = "12-bit validator boundaries";

  ValidatedAdcSample actual = validateAdcSample(0, 12);
  CHECK(twelve_bit_test, actual.status == AdcSampleStatus::Valid);
  CHECK(twelve_bit_test, actual.raw_code == 0);

  actual = validateAdcSample(4095, 12);
  CHECK(twelve_bit_test, actual.status == AdcSampleStatus::Valid);
  CHECK(twelve_bit_test, actual.raw_code == 4095);

  actual = validateAdcSample(4096, 12);
  CHECK(twelve_bit_test, actual.status == AdcSampleStatus::OutOfRange);
  CHECK(twelve_bit_test, actual.raw_code == 4096);

  const char* sixteen_bit_test = "16-bit validator boundaries";
  actual = validateAdcSample(65535, 16);
  CHECK(sixteen_bit_test, actual.status == AdcSampleStatus::Valid);
  CHECK(sixteen_bit_test, actual.raw_code == 65535);

  actual = validateAdcSample(65536, 16);
  CHECK(sixteen_bit_test, actual.status == AdcSampleStatus::OutOfRange);
  CHECK(sixteen_bit_test, actual.raw_code == 65536);
}

void testInvalidBatchConfigurationsFault() {
  const char* zero_test = "zero target faults";
  SampleBatch actual = beginSampleBatch(0U);
  CHECK(zero_test, actual.state == SampleBatchState::Fault);
  CHECK(zero_test, actual.fault == SampleBatchFault::InvalidTargetCount);
  CHECK(zero_test, actual.count == 0U);

  const char* too_large_test = "target above fixed maximum faults";
  actual = beginSampleBatch(MAX_SAMPLE_BATCH_COUNT + 1U);
  CHECK(too_large_test, actual.state == SampleBatchState::Fault);
  CHECK(too_large_test,
        actual.fault == SampleBatchFault::InvalidTargetCount);
  CHECK(too_large_test, actual.count == 0U);
}

void testSamplesRequireACollectingBatch() {
  const char* test = "sample before start faults";
  const SampleBatch actual =
      observeSample(makeEmptySampleBatch(), validSample(12U));

  CHECK(test, actual.state == SampleBatchState::Fault);
  CHECK(test, actual.fault == SampleBatchFault::SampleBeforeStart);
  CHECK(test, actual.count == 0U);
}

void testInvalidSamplesFaultAndLatch() {
  const char* status_test = "invalid validator result faults batch";
  SampleBatch actual = beginSampleBatch(2U);
  actual = observeSample(
      actual, ValidatedAdcSample{-1, AdcSampleStatus::ReadError});
  CHECK(status_test, actual.state == SampleBatchState::Fault);
  CHECK(status_test, actual.fault == SampleBatchFault::InvalidSample);
  CHECK(status_test, actual.count == 0U);

  const char* forged_code_test = "forged code above 16-bit range faults";
  actual = beginSampleBatch(2U);
  actual = observeSample(actual, validSample(MAX_BATCH_SAMPLE_CODE + 1U));
  CHECK(forged_code_test, actual.state == SampleBatchState::Fault);
  CHECK(forged_code_test,
        actual.fault == SampleBatchFault::InvalidSample);
  CHECK(forged_code_test, actual.count == 0U);

  const char* latch_test = "first batch fault latches";
  const SampleBatch after_another_sample =
      observeSample(actual, validSample(1U));
  CHECK(latch_test, after_another_sample.state == SampleBatchState::Fault);
  CHECK(latch_test,
        after_another_sample.fault == SampleBatchFault::InvalidSample);
  CHECK(latch_test, after_another_sample.count == 0U);
}

void testEveryStateRejectsAContradictoryModel() {
  SampleBatch mutated = makeEmptySampleBatch();
  mutated.sum_codes = 1U;
  expectInvalidModel("mutated Empty state is invalid", mutated);

  mutated = beginSampleBatch(2U);
  mutated.target_count = 0U;
  expectInvalidModel("mutated Collecting state is invalid", mutated);

  mutated = beginSampleBatch(1U);
  mutated = observeSample(mutated, validSample(7U));
  mutated.count = 0U;
  mutated.minimum_code = 0U;
  mutated.maximum_code = 0U;
  mutated.sum_codes = 0U;
  mutated.sum_code_squares = 0U;
  expectInvalidModel("mutated Complete state is invalid", mutated);

  mutated = beginSampleBatch(0U);
  mutated.fault = SampleBatchFault::None;
  expectInvalidModel("Fault state requires a fault reason", mutated);

  mutated = makeEmptySampleBatch();
  mutated.state = static_cast<SampleBatchState>(UINT8_C(255));
  expectInvalidModel("unknown state value is invalid", mutated);
}

void testCollectingModelMutationChecksEveryAggregate() {
  SampleBatch mutated = beginSampleBatch(4U);
  mutated.minimum_code = 1U;
  expectInvalidModel("zero-count model requires zero minimum", mutated);

  mutated = beginSampleBatch(4U);
  mutated.maximum_code = 1U;
  expectInvalidModel("zero-count model requires zero maximum", mutated);

  mutated = beginSampleBatch(4U);
  mutated.sum_codes = 1U;
  expectInvalidModel("zero-count model requires zero sum", mutated);

  mutated = beginSampleBatch(4U);
  mutated.sum_code_squares = 1U;
  expectInvalidModel("zero-count model requires zero squared sum", mutated);

  SampleBatch one_sample = beginSampleBatch(4U);
  one_sample = observeSample(one_sample, validSample(10U));

  mutated = one_sample;
  mutated.maximum_code = 11U;
  expectInvalidModel("one sample requires equal extrema", mutated);

  mutated = one_sample;
  mutated.maximum_code = MAX_BATCH_SAMPLE_CODE + 1U;
  expectInvalidModel("maximum code stays in the public range", mutated);

  mutated = one_sample;
  mutated.sum_codes = 11U;
  expectInvalidModel("one-sample sum must equal its code", mutated);

  mutated = one_sample;
  mutated.sum_code_squares = 101U;
  expectInvalidModel("one-sample squared sum must match its code", mutated);

  SampleBatch two_samples = beginSampleBatch(4U);
  two_samples = observeSample(two_samples, validSample(10U));
  two_samples = observeSample(two_samples, validSample(20U));

  mutated = two_samples;
  mutated.minimum_code = 21U;
  expectInvalidModel("minimum cannot exceed maximum", mutated);

  mutated = two_samples;
  mutated.sum_codes = 29U;
  expectInvalidModel("sum cannot omit an observed extreme", mutated);

  mutated = two_samples;
  mutated.sum_codes = 31U;
  expectInvalidModel("sum cannot exceed observed-extreme bounds", mutated);

  mutated = two_samples;
  mutated.sum_code_squares = 499U;
  expectInvalidModel("squared sum cannot omit an observed extreme", mutated);

  mutated = two_samples;
  mutated.sum_code_squares = 501U;
  expectInvalidModel("squared sum cannot exceed extreme bounds", mutated);

  SampleBatch four_samples = beginSampleBatch(5U);
  four_samples = observeSample(four_samples, validSample(0U));
  four_samples = observeSample(four_samples, validSample(10U));
  four_samples = observeSample(four_samples, validSample(10U));
  four_samples = observeSample(four_samples, validSample(20U));
  mutated = four_samples;
  mutated.sum_codes = 60U;
  mutated.sum_code_squares = 400U;
  expectInvalidModel("second moment must agree with the sum", mutated);

  mutated = beginSampleBatch(MAX_SAMPLE_BATCH_COUNT);
  mutated.count = MAX_SAMPLE_BATCH_COUNT + 1U;
  expectInvalidModel("count cannot exceed the public maximum", mutated);

  mutated = beginSampleBatch(4U);
  mutated.count = mutated.target_count;
  expectInvalidModel("Collecting count must remain below target", mutated);

  mutated = beginSampleBatch(4U);
  mutated.fault = SampleBatchFault::InvalidSample;
  expectInvalidModel("Collecting state cannot carry a fault", mutated);
}

void testFaultReasonMustMatchPreservedModel() {
  SampleBatch mutated = beginSampleBatch(0U);
  mutated.target_count = 1U;
  expectInvalidModel("InvalidTargetCount requires an invalid target", mutated);

  mutated = observeSample(makeEmptySampleBatch(), validSample(1U));
  mutated.target_count = 1U;
  expectInvalidModel("SampleBeforeStart preserves the empty model", mutated);

  mutated = beginSampleBatch(2U);
  mutated = observeSample(
      mutated, ValidatedAdcSample{-1, AdcSampleStatus::ReadError});
  mutated.count = mutated.target_count;
  expectInvalidModel("InvalidSample preserves a partial model", mutated);

  mutated = beginSampleBatch(2U);
  mutated = observeSample(mutated, validSample(3U));
  mutated = observeSample(mutated, validSample(3U));
  mutated = observeSample(mutated, validSample(3U));
  mutated.count = 1U;
  mutated.sum_codes = 3U;
  mutated.sum_code_squares = 9U;
  expectInvalidModel("SampleAfterComplete preserves a complete model", mutated);

  mutated = beginSampleBatch(0U);
  mutated.fault = static_cast<SampleBatchFault>(UINT8_C(255));
  expectInvalidModel("unknown fault value is invalid", mutated);
}

void testCompleteModelRejectsImpossibleAccumulator() {
  SampleBatch mutated = beginSampleBatch(2U);
  mutated = observeSample(mutated, validSample(4U));
  mutated = observeSample(mutated, validSample(8U));
  mutated.sum_codes = UINT64_MAX;
  expectInvalidModel("complete model refuses a corrupt sum", mutated);
}

void testIncompleteBatchHasNoSummary() {
  const char* test = "incomplete batches do not invent statistics";
  SampleBatch batch = beginSampleBatch(4U);
  batch = observeSample(batch, validSample(10U));
  batch = observeSample(batch, validSample(20U));
  const SampleBatchSummary summary = summarizeSampleBatch(batch);

  CHECK(test, batch.state == SampleBatchState::Collecting);
  CHECK(test, batch.count == 2U);
  CHECK(test, summary.status == SampleBatchSummaryStatus::Incomplete);
  CHECK(test, summary.count == 2U);
  CHECK(test, summary.minimum_code == 0U);
  CHECK(test, summary.maximum_code == 0U);
  CHECK(test, summary.peak_to_peak_codes == 0U);
  CHECK(test, summary.mean_code == 0.0);
  CHECK(test, summary.population_variance_codes_squared == 0.0);
  CHECK(test, summary.population_standard_deviation_codes == 0.0);
}

void testExactTargetCompletesAndExtraSampleFaults() {
  const char* exact_test = "batch completes on exact target";
  SampleBatch batch = beginSampleBatch(2U);
  batch = observeSample(batch, validSample(4U));
  CHECK(exact_test, batch.state == SampleBatchState::Collecting);
  CHECK(exact_test, batch.count == 1U);

  batch = observeSample(batch, validSample(8U));
  CHECK(exact_test, batch.state == SampleBatchState::Complete);
  CHECK(exact_test, batch.fault == SampleBatchFault::None);
  CHECK(exact_test, batch.count == 2U);

  const char* extra_test = "sample after complete faults instead of extending";
  const SampleBatch after_extra = observeSample(batch, validSample(12U));
  CHECK(extra_test, after_extra.state == SampleBatchState::Fault);
  CHECK(extra_test,
        after_extra.fault == SampleBatchFault::SampleAfterComplete);
  CHECK(extra_test, after_extra.count == 2U);
  CHECK(extra_test, after_extra.sum_codes == 12U);
}

void testConstantSequenceStatistics() {
  const char* test = "constant sequence has zero spread and variance";
  SampleBatch batch = beginSampleBatch(4U);
  for (std::uint32_t i = 0U; i < 4U; ++i) {
    batch = observeSample(batch, validSample(1234U));
  }

  const SampleBatchSummary summary = summarizeSampleBatch(batch);
  CHECK(test, summary.status == SampleBatchSummaryStatus::Available);
  CHECK(test, summary.count == 4U);
  CHECK(test, summary.minimum_code == 1234U);
  CHECK(test, summary.maximum_code == 1234U);
  CHECK(test, summary.peak_to_peak_codes == 0U);
  CHECK(test, nearlyEqual(summary.mean_code, 1234.0));
  CHECK(test, nearlyEqual(summary.population_variance_codes_squared, 0.0));
  CHECK(test,
        nearlyEqual(summary.population_standard_deviation_codes, 0.0));
}

void testKnownSequenceStatistics() {
  const char* test = "1 2 3 4 sequence has known population statistics";
  SampleBatch batch = beginSampleBatch(4U);
  for (std::uint32_t code = 1U; code <= 4U; ++code) {
    batch = observeSample(batch, validSample(code));
  }

  const SampleBatchSummary summary = summarizeSampleBatch(batch);
  CHECK(test, summary.status == SampleBatchSummaryStatus::Available);
  CHECK(test, summary.count == 4U);
  CHECK(test, summary.minimum_code == 1U);
  CHECK(test, summary.maximum_code == 4U);
  CHECK(test, summary.peak_to_peak_codes == 3U);
  CHECK(test, nearlyEqual(summary.mean_code, 2.5));
  CHECK(test, nearlyEqual(summary.population_variance_codes_squared, 1.25));
  CHECK(test,
        nearlyEqual(summary.population_standard_deviation_codes,
                    std::sqrt(1.25)));
}

void testMaximumLengthSixteenBitBatchFitsAccumulators() {
  const char* test = "maximum 16-bit batch fits both uint64 accumulators";
  SampleBatch batch = beginSampleBatch(MAX_SAMPLE_BATCH_COUNT);
  for (std::uint32_t i = 0U; i < MAX_SAMPLE_BATCH_COUNT; ++i) {
    batch = observeSample(batch, validSample(MAX_BATCH_SAMPLE_CODE));
  }

  constexpr std::uint64_t expected_sum =
      UINT64_C(4096) * UINT64_C(65535);
  constexpr std::uint64_t expected_sum_of_squares =
      UINT64_C(4096) * UINT64_C(65535) * UINT64_C(65535);

  CHECK(test, batch.state == SampleBatchState::Complete);
  CHECK(test, batch.count == MAX_SAMPLE_BATCH_COUNT);
  CHECK(test, batch.sum_codes == expected_sum);
  CHECK(test, batch.sum_code_squares == expected_sum_of_squares);

  const SampleBatchSummary summary = summarizeSampleBatch(batch);
  CHECK(test, summary.status == SampleBatchSummaryStatus::Available);
  CHECK(test, summary.minimum_code == MAX_BATCH_SAMPLE_CODE);
  CHECK(test, summary.maximum_code == MAX_BATCH_SAMPLE_CODE);
  CHECK(test, summary.peak_to_peak_codes == 0U);
  CHECK(test,
        nearlyEqual(summary.mean_code,
                    static_cast<double>(MAX_BATCH_SAMPLE_CODE)));
  CHECK(test, nearlyEqual(summary.population_variance_codes_squared, 0.0));
  CHECK(test,
        nearlyEqual(summary.population_standard_deviation_codes, 0.0));
}

void testResetClearsCompleteAndFaultedModels() {
  const char* complete_test = "reset clears a complete model to Empty";
  SampleBatch complete = beginSampleBatch(1U);
  complete = observeSample(complete, validSample(42U));
  SampleBatch actual = resetSampleBatch(complete);
  const SampleBatch empty = makeEmptySampleBatch();

  CHECK(complete_test, actual.state == empty.state);
  CHECK(complete_test, actual.fault == empty.fault);
  CHECK(complete_test, actual.target_count == empty.target_count);
  CHECK(complete_test, actual.count == empty.count);
  CHECK(complete_test, actual.sum_codes == empty.sum_codes);
  CHECK(complete_test, actual.sum_code_squares == empty.sum_code_squares);

  const char* fault_test = "reset clears a faulted model to Empty";
  SampleBatch faulted = beginSampleBatch(0U);
  actual = resetSampleBatch(faulted);
  CHECK(fault_test, actual.state == SampleBatchState::Empty);
  CHECK(fault_test, actual.fault == SampleBatchFault::None);
  CHECK(fault_test, actual.target_count == 0U);
  CHECK(fault_test, actual.count == 0U);
}

void testUnavailableSummaryStates() {
  const char* empty_test = "empty summary is explicitly unavailable";
  SampleBatchSummary summary = summarizeSampleBatch(makeEmptySampleBatch());
  CHECK(empty_test, summary.status == SampleBatchSummaryStatus::Empty);
  CHECK(empty_test, summary.count == 0U);

  const char* fault_test = "fault summary preserves reason without statistics";
  summary = summarizeSampleBatch(beginSampleBatch(0U));
  CHECK(fault_test, summary.status == SampleBatchSummaryStatus::Fault);
  CHECK(fault_test, summary.fault == SampleBatchFault::InvalidTargetCount);
  CHECK(fault_test, summary.count == 0U);
  CHECK(fault_test, summary.mean_code == 0.0);
}

}  // namespace

int main() {
  testValidatorRejectsBadResolution();
  testValidatorRejectsReadFailure();
  testValidatorAcceptsEndpointsAndRejectsOnePastMaximum();
  testInvalidBatchConfigurationsFault();
  testSamplesRequireACollectingBatch();
  testInvalidSamplesFaultAndLatch();
  testEveryStateRejectsAContradictoryModel();
  testCollectingModelMutationChecksEveryAggregate();
  testFaultReasonMustMatchPreservedModel();
  testCompleteModelRejectsImpossibleAccumulator();
  testIncompleteBatchHasNoSummary();
  testExactTargetCompletesAndExtraSampleFaults();
  testConstantSequenceStatistics();
  testKnownSequenceStatistics();
  testMaximumLengthSixteenBitBatchFitsAccumulators();
  testResetClearsCompleteAndFaultedModels();
  testUnavailableSummaryStates();

  if (failure_count != 0) {
    std::cerr << failure_count
              << " quantization/statistics test check(s) failed\n";
    return 1;
  }

  std::cout << "All quantization/statistics tests passed\n";
  return 0;
}

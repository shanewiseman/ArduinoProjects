#include "../service_budget.h"

#include <cstdint>
#include <iostream>
#include <limits>

using giga_learning::ServiceBudget;
using giga_learning::LatenessObservation;
using giga_learning::LatenessStats;
using giga_learning::ServiceObservation;
using giga_learning::ServiceStats;
using giga_learning::beginNextServiceWindow;
using giga_learning::beginNextLatenessWindow;
using giga_learning::makeLatenessStats;
using giga_learning::makeServiceStats;
using giga_learning::observeLateness;
using giga_learning::observeService;

namespace {

constexpr ServiceBudget STANDARD_BUDGET{100, 50};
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

void expectStats(const char* test,
                 const ServiceStats& actual,
                 const ServiceStats& expected) {
  CHECK(test, actual.has_previous_start == expected.has_previous_start);
  CHECK(test, actual.previous_start_us == expected.previous_start_us);
  CHECK(test, actual.observation_count == expected.observation_count);
  CHECK(test,
        actual.gap_observation_count == expected.gap_observation_count);
  CHECK(test,
        actual.max_observed_start_gap_us ==
            expected.max_observed_start_gap_us);
  CHECK(test,
        actual.max_observed_required_work_us ==
            expected.max_observed_required_work_us);
  CHECK(test,
        actual.start_gap_miss_count == expected.start_gap_miss_count);
  CHECK(test,
        actual.required_work_miss_count ==
            expected.required_work_miss_count);
}

void expectObservation(const char* test,
                       const ServiceObservation& actual,
                       const ServiceObservation& expected) {
  expectStats(test, actual.next, expected.next);
  CHECK(test, actual.gap_available == expected.gap_available);
  CHECK(test, actual.start_gap_us == expected.start_gap_us);
  CHECK(test, actual.required_work_us == expected.required_work_us);
  CHECK(test, actual.start_gap_missed == expected.start_gap_missed);
  CHECK(test,
        actual.required_work_missed == expected.required_work_missed);
}

void testFreshStats() {
  const char* test = "fresh statistics are empty";
  const ServiceStats actual = makeServiceStats();
  const ServiceStats expected{false, 0, 0, 0, 0, 0, 0, 0};

  expectStats(test, actual, expected);
}

void testFirstObservationHasWorkButNoGap() {
  const char* nominal_test = "first observation has work but no gap";
  ServiceObservation actual =
      observeService(makeServiceStats(), 1000, 1030, STANDARD_BUDGET);
  ServiceObservation expected{
      ServiceStats{true, 1000, 1, 0, 0, 30, 0, 0},
      false,
      0,
      30,
      false,
      false};
  expectObservation(nominal_test, actual, expected);

  const char* missed_test =
      "first observation can miss required-work budget without a gap";
  actual = observeService(makeServiceStats(), 2000, 2051,
                          STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 2000, 1, 0, 0, 51, 0, 1},
      false,
      0,
      51,
      false,
      true};
  expectObservation(missed_test, actual, expected);
}

void testStartGapBudgetBoundaries() {
  const ServiceStats seed{true, 1000, 0, 0, 0, 0, 0, 0};

  const char* below_test = "start gap below budget";
  ServiceObservation actual =
      observeService(seed, 1099, 1109, STANDARD_BUDGET);
  ServiceObservation expected{
      ServiceStats{true, 1099, 1, 1, 99, 10, 0, 0},
      true,
      99,
      10,
      false,
      false};
  expectObservation(below_test, actual, expected);

  const char* exact_test = "start gap at exact budget";
  actual = observeService(seed, 1100, 1110, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1100, 1, 1, 100, 10, 0, 0},
      true,
      100,
      10,
      false,
      false};
  expectObservation(exact_test, actual, expected);

  const char* above_test = "start gap above budget";
  actual = observeService(seed, 1101, 1111, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1101, 1, 1, 101, 10, 1, 0},
      true,
      101,
      10,
      true,
      false};
  expectObservation(above_test, actual, expected);
}

void testRequiredWorkBudgetBoundaries() {
  const ServiceStats seed{true, 1000, 0, 0, 0, 0, 0, 0};

  const char* below_test = "required work below budget";
  ServiceObservation actual =
      observeService(seed, 1010, 1059, STANDARD_BUDGET);
  ServiceObservation expected{
      ServiceStats{true, 1010, 1, 1, 10, 49, 0, 0},
      true,
      10,
      49,
      false,
      false};
  expectObservation(below_test, actual, expected);

  const char* exact_test = "required work at exact budget";
  actual = observeService(seed, 1010, 1060, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1010, 1, 1, 10, 50, 0, 0},
      true,
      10,
      50,
      false,
      false};
  expectObservation(exact_test, actual, expected);

  const char* above_test = "required work above budget";
  actual = observeService(seed, 1010, 1061, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1010, 1, 1, 10, 51, 0, 1},
      true,
      10,
      51,
      false,
      true};
  expectObservation(above_test, actual, expected);
}

void testBothBudgetsCanMissInOneObservation() {
  const char* test = "both budgets miss in one observation";
  const ServiceStats seed{true, 1000, 0, 0, 0, 0, 0, 0};
  const ServiceObservation actual =
      observeService(seed, 1101, 1152, STANDARD_BUDGET);
  const ServiceObservation expected{
      ServiceStats{true, 1101, 1, 1, 101, 51, 1, 1},
      true,
      101,
      51,
      true,
      true};

  expectObservation(test, actual, expected);
}

void testMaximaRetentionAndGrowth() {
  const char* retained_test = "smaller observations retain maxima";
  const ServiceStats seed{true, 1000, 5, 4, 90, 40, 2, 3};
  ServiceObservation actual =
      observeService(seed, 1080, 1110, STANDARD_BUDGET);
  ServiceObservation expected{
      ServiceStats{true, 1080, 6, 5, 90, 40, 2, 3},
      true,
      80,
      30,
      false,
      false};
  expectObservation(retained_test, actual, expected);

  const char* boundary_growth_test =
      "larger exact-budget observations grow maxima without misses";
  actual = observeService(actual.next, 1180, 1230, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1180, 7, 6, 100, 50, 2, 3},
      true,
      100,
      50,
      false,
      false};
  expectObservation(boundary_growth_test, actual, expected);

  const char* missed_growth_test =
      "larger missed observations grow both maxima and miss counters";
  actual = observeService(actual.next, 1300, 1370, STANDARD_BUDGET);
  expected = ServiceObservation{
      ServiceStats{true, 1300, 8, 7, 120, 70, 3, 4},
      true,
      120,
      70,
      true,
      true};
  expectObservation(missed_growth_test, actual, expected);
}

void testStartTimestampRollover() {
  const char* test = "start-gap subtraction crosses timer rollover";
  const ServiceStats seed{
      true, UINT32_C(0xFFFFFFF0), 3, 2, 20, 10, 1, 1};
  constexpr ServiceBudget budget{32, 16};
  const ServiceObservation actual = observeService(
      seed, UINT32_C(0x00000010), UINT32_C(0x00000020), budget);
  const ServiceObservation expected{
      ServiceStats{true, UINT32_C(0x00000010), 4, 3, 32, 16, 1, 1},
      true,
      32,
      16,
      false,
      false};

  expectObservation(test, actual, expected);
}

void testFinishTimestampRollover() {
  const char* test = "required-work subtraction crosses timer rollover";
  const ServiceStats seed{
      true, UINT32_C(0xFFFFFFE0), 4, 3, 8, 24, 0, 0};
  constexpr ServiceBudget budget{16, 48};
  const ServiceObservation actual = observeService(
      seed, UINT32_C(0xFFFFFFF0), UINT32_C(0x00000020), budget);
  const ServiceObservation expected{
      ServiceStats{true, UINT32_C(0xFFFFFFF0), 5, 4, 16, 48, 0, 0},
      true,
      16,
      48,
      false,
      false};

  expectObservation(test, actual, expected);
}

void testZeroBudgets() {
  const char* zero_test = "zero budgets accept zero-duration measurements";
  constexpr ServiceBudget zero_budget{0, 0};
  ServiceObservation actual =
      observeService(makeServiceStats(), 10, 10, zero_budget);
  ServiceObservation expected{
      ServiceStats{true, 10, 1, 0, 0, 0, 0, 0},
      false,
      0,
      0,
      false,
      false};
  expectObservation(zero_test, actual, expected);

  const char* available_zero_test =
      "zero budgets accept an available zero start gap";
  actual = observeService(actual.next, 10, 10, zero_budget);
  expected = ServiceObservation{
      ServiceStats{true, 10, 2, 1, 0, 0, 0, 0},
      true,
      0,
      0,
      false,
      false};
  expectObservation(available_zero_test, actual, expected);

  const char* positive_test = "zero budgets reject positive measurements";
  actual = observeService(actual.next, 11, 12, zero_budget);
  expected = ServiceObservation{
      ServiceStats{true, 11, 3, 2, 1, 1, 1, 1},
      true,
      1,
      1,
      true,
      true};
  expectObservation(positive_test, actual, expected);
}

void testSeededCountersWrapModuloUint32() {
  const char* test = "seeded counters wrap modulo uint32";
  const uint32_t maximum = std::numeric_limits<uint32_t>::max();
  const ServiceStats seed{
      true, 100, maximum, maximum, 8, 8, maximum, maximum};
  constexpr ServiceBudget budget{9, 9};
  const ServiceObservation actual =
      observeService(seed, 110, 120, budget);
  const ServiceObservation expected{
      ServiceStats{true, 110, 0, 0, 10, 10, 0, 0},
      true,
      10,
      10,
      true,
      true};

  expectObservation(test, actual, expected);
}

void testBeginNextServiceWindow() {
  const char* reset_test =
      "new window clears aggregates and preserves start anchor";
  const ServiceStats reported{true, 1000, 9, 8, 70, 40, 2, 3};
  const ServiceStats reset = beginNextServiceWindow(reported);
  const ServiceStats expected_reset{true, 1000, 0, 0, 0, 0, 0, 0};
  expectStats(reset_test, reset, expected_reset);

  const char* reporting_gap_test =
      "first pass after reset includes reporting time in start gap";
  constexpr ServiceBudget reporting_budget{200, 20};
  const ServiceObservation actual =
      observeService(reset, 1250, 1260, reporting_budget);
  const ServiceObservation expected{
      ServiceStats{true, 1250, 1, 1, 250, 10, 1, 0},
      true,
      250,
      10,
      true,
      false};
  expectObservation(reporting_gap_test, actual, expected);

  const char* no_anchor_test =
      "new window preserves an unavailable anchor and its timestamp";
  const ServiceStats no_anchor{false, 77, 6, 5, 40, 30, 2, 1};
  const ServiceStats no_anchor_reset = beginNextServiceWindow(no_anchor);
  const ServiceStats expected_no_anchor{false, 77, 0, 0, 0, 0, 0, 0};
  expectStats(no_anchor_test, no_anchor_reset, expected_no_anchor);
}

void testLatenessBoundariesMaximaWrapAndReset() {
  const char* fresh_test = "fresh lateness statistics are empty";
  LatenessStats stats = makeLatenessStats();
  CHECK(fresh_test, stats.observation_count == 0);
  CHECK(fresh_test, stats.max_observed_lateness_ms == 0);
  CHECK(fresh_test, stats.miss_count == 0);

  const char* boundary_test = "lateness uses strict over-budget boundary";
  LatenessObservation observation = observeLateness(stats, 2, 3);
  CHECK(boundary_test, !observation.missed);
  CHECK(boundary_test, observation.next.observation_count == 1);
  CHECK(boundary_test, observation.next.max_observed_lateness_ms == 2);
  CHECK(boundary_test, observation.next.miss_count == 0);

  observation = observeLateness(observation.next, 3, 3);
  CHECK(boundary_test, !observation.missed);
  CHECK(boundary_test, observation.next.observation_count == 2);
  CHECK(boundary_test, observation.next.max_observed_lateness_ms == 3);
  CHECK(boundary_test, observation.next.miss_count == 0);

  observation = observeLateness(observation.next, 4, 3);
  CHECK(boundary_test, observation.missed);
  CHECK(boundary_test, observation.next.observation_count == 3);
  CHECK(boundary_test, observation.next.max_observed_lateness_ms == 4);
  CHECK(boundary_test, observation.next.miss_count == 1);

  observation = observeLateness(observation.next, 1, 3);
  CHECK(boundary_test, !observation.missed);
  CHECK(boundary_test, observation.next.observation_count == 4);
  CHECK(boundary_test, observation.next.max_observed_lateness_ms == 4);
  CHECK(boundary_test, observation.next.miss_count == 1);

  const char* wrap_test = "lateness diagnostic counters wrap modulo uint32";
  const std::uint32_t maximum =
      std::numeric_limits<std::uint32_t>::max();
  const LatenessStats wrapping{maximum, 7, maximum};
  observation = observeLateness(wrapping, 8, 7);
  CHECK(wrap_test, observation.missed);
  CHECK(wrap_test, observation.next.observation_count == 0);
  CHECK(wrap_test, observation.next.max_observed_lateness_ms == 8);
  CHECK(wrap_test, observation.next.miss_count == 0);

  const char* reset_test = "lateness window reset clears all aggregates";
  const LatenessStats reset = beginNextLatenessWindow(observation.next);
  CHECK(reset_test, reset.observation_count == 0);
  CHECK(reset_test, reset.max_observed_lateness_ms == 0);
  CHECK(reset_test, reset.miss_count == 0);
}

#undef CHECK

}  // namespace

int main() {
  testFreshStats();
  testFirstObservationHasWorkButNoGap();
  testStartGapBudgetBoundaries();
  testRequiredWorkBudgetBoundaries();
  testBothBudgetsCanMissInOneObservation();
  testMaximaRetentionAndGrowth();
  testStartTimestampRollover();
  testFinishTimestampRollover();
  testZeroBudgets();
  testSeededCountersWrapModuloUint32();
  testBeginNextServiceWindow();
  testLatenessBoundariesMaximaWrapAndReset();

  if (failure_count != 0) {
    std::cerr << failure_count << " service-budget test(s) failed\n";
    return 1;
  }

  std::cout << "All service-budget tests passed\n";
  return 0;
}

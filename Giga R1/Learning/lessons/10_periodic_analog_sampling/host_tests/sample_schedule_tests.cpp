#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "sample_schedule.h"

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

void testInvalidPeriodsFaultAtConstruction() {
  const auto zero = giga_learning::makeSampleSchedule(100, 0);
  expect(zero.state == giga_learning::SampleScheduleState::Fault,
         "zero period must fault");
  expect(zero.fault == giga_learning::SampleScheduleFault::InvalidPeriod,
         "zero period must name InvalidPeriod");

  const auto ambiguous = giga_learning::makeSampleSchedule(100, 0x80000000u);
  expect(ambiguous.state == giga_learning::SampleScheduleState::Fault,
         "a period outside the half range must fault");
}

void testMaximumPeriodIsAccepted() {
  const auto initial = giga_learning::makeSampleSchedule(
      100u, giga_learning::MAX_UNAMBIGUOUS_PERIOD_US);
  expect(initial.state == giga_learning::SampleScheduleState::Waiting,
         "the maximum unambiguous period must be accepted");
  expect(initial.fault == giga_learning::SampleScheduleFault::None,
         "a valid maximum period must have no fault");
  expect(initial.next_due_us == 0x80000063u,
         "maximum-period deadline addition must use modulo arithmetic");

  const auto early = giga_learning::serviceSampleSchedule(
      initial, initial.next_due_us - 1u);
  expect(!early.sample_due,
         "one microsecond before a maximum-period deadline must be early");

  const auto exact = giga_learning::serviceSampleSchedule(
      early.model, initial.next_due_us);
  expect(exact.sample_due,
         "the exact maximum-period deadline must request one sample");
  expect(exact.model.next_due_us == 98u,
         "the next maximum-period deadline may wrap modulo 2^32");
}

void testFirstDeadlineAndEarlyService() {
  const auto initial = giga_learning::makeSampleSchedule(1000, 100);
  expect(initial.next_due_us == 1100, "first deadline must be one period away");

  const auto early = giga_learning::serviceSampleSchedule(initial, 1099);
  expect(!early.sample_due, "an early service must not sample");
  expect(early.model.sample_count == 0, "an early service must not count");

  const auto exact = giga_learning::serviceSampleSchedule(early.model, 1100);
  expect(exact.sample_due, "the exact deadline must sample");
  expect(exact.scheduled_at_us == 1100, "exact sample must retain deadline");
  expect(exact.lateness_us == 0, "exact deadline has zero lateness");
  expect(exact.missed_slot_count == 0, "exact deadline misses no slots");
  expect(exact.model.next_due_us == 1200, "schedule must stay anchored");
  expect(exact.model.sample_count == 1, "sample count must advance");
}

void testLateServiceSkipsRatherThanBursts() {
  const auto initial = giga_learning::makeSampleSchedule(1000, 100);

  const auto one_period_late =
      giga_learning::serviceSampleSchedule(initial, 1200);
  expect(one_period_late.sample_due, "late service must take one real sample");
  expect(one_period_late.missed_slot_count == 1,
         "one older slot must be counted as missed");
  expect(one_period_late.scheduled_at_us == 1200,
         "sample must represent the newest due slot");
  expect(one_period_late.lateness_us == 0,
         "service exactly on newest slot has zero residual lateness");
  expect(one_period_late.model.next_due_us == 1300,
         "next deadline must remain on the original phase");

  const auto several_late =
      giga_learning::serviceSampleSchedule(initial, 1357);
  expect(several_late.missed_slot_count == 2,
         "two older slots must be counted as missed");
  expect(several_late.scheduled_at_us == 1300,
         "late sample must attach to latest due slot");
  expect(several_late.lateness_us == 57,
         "lateness must be relative to latest due slot");
  expect(several_late.model.total_missed_slot_count == 2,
         "miss total must accumulate skipped slots");
  expect(several_late.model.sample_count == 1,
         "one service call must never fabricate multiple samples");
}

void testServiceJustBeforeFollowingSlot() {
  const auto initial = giga_learning::makeSampleSchedule(1000, 100);
  const auto decision = giga_learning::serviceSampleSchedule(initial, 1199);
  expect(decision.sample_due, "a due sample may be serviced late");
  expect(decision.missed_slot_count == 0,
         "the following slot is not missed before its deadline");
  expect(decision.lateness_us == 99, "residual lateness must be preserved");
  expect(decision.model.next_due_us == 1200,
         "the anchored next slot can be close after a late service");
}

void testSequentialPhaseAndCumulativeCounts() {
  auto model = giga_learning::makeSampleSchedule(1000, 100);

  const auto first = giga_learning::serviceSampleSchedule(model, 1105);
  expect(first.sample_due, "the first late service must sample once");
  expect(first.scheduled_at_us == 1100,
         "the first sample must remain on the original phase");
  expect(first.model.sample_count == 1,
         "the first acquisition must increment the sample count once");
  expect(first.model.total_missed_slot_count == 0,
         "residual lateness below one period must not create a miss");

  const auto early =
      giga_learning::serviceSampleSchedule(first.model, 1199);
  expect(!early.sample_due, "an early sequential service must not sample");
  expect(early.model.sample_count == 1,
         "an early service must preserve the cumulative sample count");

  const auto second =
      giga_learning::serviceSampleSchedule(early.model, 1357);
  expect(second.sample_due, "a later sequential service must sample once");
  expect(second.scheduled_at_us == 1300,
         "a late sequential sample must select the newest due phase slot");
  expect(second.missed_slot_count == 1,
         "the older sequential slot must be counted as missed");
  expect(second.model.sample_count == 2,
         "two decisions must represent two real acquisition attempts");
  expect(second.model.total_missed_slot_count == 1,
         "the cumulative missed count must include the skipped older slot");
  expect(second.model.next_due_us == 1400,
         "sequential lateness must not move the anchored phase");

  const auto third =
      giga_learning::serviceSampleSchedule(second.model, 1805);
  expect(third.scheduled_at_us == 1800,
         "a later overload must still select a phase-aligned slot");
  expect(third.missed_slot_count == 4,
         "four older slots must be skipped from the 1400 deadline");
  expect(third.model.sample_count == 3,
         "one overloaded service must add only one acquisition attempt");
  expect(third.model.total_missed_slot_count == 5,
         "missed slots must accumulate across sequential decisions");
  expect(third.model.next_due_us == 1900,
         "the anchored phase must survive repeated lateness");
}

void testTimestampRollover() {
  const std::uint32_t near_wrap =
      std::numeric_limits<std::uint32_t>::max() - 50u;
  const auto initial = giga_learning::makeSampleSchedule(near_wrap, 100);
  expect(initial.next_due_us == 49u, "deadline addition must wrap modulo 2^32");

  const auto early = giga_learning::serviceSampleSchedule(initial, 20);
  expect(!early.sample_due, "pre-deadline time after wrap must remain early");

  const auto due = giga_learning::serviceSampleSchedule(initial, 60);
  expect(due.sample_due, "post-wrap deadline must be serviced");
  expect(due.scheduled_at_us == 49u, "wrapped scheduled time must be retained");
  expect(due.lateness_us == 11u, "wrapped subtraction must yield lateness");
}

void testMultiSlotLatenessAcrossTimestampRollover() {
  const std::uint32_t near_wrap =
      std::numeric_limits<std::uint32_t>::max() - 50u;
  const auto initial = giga_learning::makeSampleSchedule(near_wrap, 100);

  const auto late = giga_learning::serviceSampleSchedule(initial, 360u);
  expect(late.sample_due,
         "multi-slot service after timestamp wrap must sample once");
  expect(late.missed_slot_count == 3u,
         "three older wrapped slots must be counted as missed");
  expect(late.scheduled_at_us == 349u,
         "the newest wrapped due slot must be selected");
  expect(late.lateness_us == 11u,
         "residual lateness must survive a multi-slot timestamp wrap");
  expect(late.model.next_due_us == 449u,
         "the next deadline must stay on the wrapped anchored phase");
  expect(late.model.sample_count == 1u,
         "multi-slot lateness must still request only one real sample");
  expect(late.model.total_missed_slot_count == 3u,
         "wrapped missed slots must enter the cumulative diagnostic count");
}

void testDiagnosticCountersWrapModulo() {
  auto model = giga_learning::makeSampleSchedule(0, 100);
  model.sample_count = std::numeric_limits<std::uint32_t>::max();
  model.total_missed_slot_count = std::numeric_limits<std::uint32_t>::max();

  const auto decision = giga_learning::serviceSampleSchedule(model, 200);
  expect(decision.model.sample_count == 0,
         "sample counter must have documented modulo wrap");
  expect(decision.model.total_missed_slot_count == 0,
         "miss counter must have documented modulo wrap");
}

void testCorruptModelsFaultAndStayFaulted() {
  auto invalid_state = giga_learning::makeSampleSchedule(0, 100);
  invalid_state.state = static_cast<giga_learning::SampleScheduleState>(99);
  const auto state_result =
      giga_learning::serviceSampleSchedule(invalid_state, 100);
  expect(state_result.model.state == giga_learning::SampleScheduleState::Fault,
         "unknown state must fault");
  expect(state_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "unknown state must name InvalidState");

  auto waiting_with_fault = giga_learning::makeSampleSchedule(0, 100);
  waiting_with_fault.fault =
      giga_learning::SampleScheduleFault::InvalidPeriod;
  const auto waiting_pair_result =
      giga_learning::serviceSampleSchedule(waiting_with_fault, 100);
  expect(waiting_pair_result.model.state ==
             giga_learning::SampleScheduleState::Fault,
         "Waiting with a real fault must normalize to Fault");
  expect(waiting_pair_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "a contradictory Waiting/fault pairing must name InvalidState");

  auto waiting_with_unknown_fault =
      giga_learning::makeSampleSchedule(0, 100);
  waiting_with_unknown_fault.fault =
      static_cast<giga_learning::SampleScheduleFault>(99);
  const auto waiting_unknown_result =
      giga_learning::serviceSampleSchedule(waiting_with_unknown_fault, 100);
  expect(waiting_unknown_result.model.state ==
             giga_learning::SampleScheduleState::Fault,
         "Waiting with an unknown fault enum must normalize to Fault");
  expect(waiting_unknown_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "an unknown Waiting fault enum must latch a real InvalidState");
  const auto normalized_latched = giga_learning::serviceSampleSchedule(
      waiting_unknown_result.model, 200);
  expect(normalized_latched.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "a normalized corrupt-pair fault must remain latched");
  expect(!normalized_latched.sample_due,
         "a normalized corrupt-pair fault must never request a sample");

  auto fault_without_reason = giga_learning::makeSampleSchedule(0, 100);
  fault_without_reason.state = giga_learning::SampleScheduleState::Fault;
  const auto missing_reason_result =
      giga_learning::serviceSampleSchedule(fault_without_reason, 100);
  expect(missing_reason_result.model.state ==
             giga_learning::SampleScheduleState::Fault,
         "Fault with None must remain faulted");
  expect(missing_reason_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "Fault with None must normalize to a real InvalidState fault");

  auto fault_with_unknown_reason =
      giga_learning::makeSampleSchedule(0, 100);
  fault_with_unknown_reason.state =
      giga_learning::SampleScheduleState::Fault;
  fault_with_unknown_reason.fault =
      static_cast<giga_learning::SampleScheduleFault>(99);
  const auto unknown_reason_result =
      giga_learning::serviceSampleSchedule(fault_with_unknown_reason, 100);
  expect(unknown_reason_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidState,
         "Fault with an unknown reason must normalize deterministically");

  auto invalid_period = giga_learning::makeSampleSchedule(0, 100);
  invalid_period.period_us = 0;
  const auto period_result =
      giga_learning::serviceSampleSchedule(invalid_period, 100);
  expect(period_result.model.fault ==
             giga_learning::SampleScheduleFault::InvalidPeriod,
         "corrupt period must fault");

  const auto latched =
      giga_learning::serviceSampleSchedule(period_result.model, 200);
  expect(latched.model.fault == period_result.model.fault,
         "first fault must remain latched");
  expect(!latched.sample_due, "faulted schedule must never request a sample");

  auto coherent_fault = giga_learning::makeSampleSchedule(0, 0);
  coherent_fault.sample_count = 7;
  const auto coherent_latched =
      giga_learning::serviceSampleSchedule(coherent_fault, 500);
  expect(coherent_latched.model.fault ==
             giga_learning::SampleScheduleFault::InvalidPeriod,
         "a coherent fault must retain its first real reason");
  expect(coherent_latched.model.sample_count == 7,
         "fault latching must preserve diagnostic state");
  expect(!coherent_latched.sample_due,
         "a coherent fault must never request another sample");
}

}  // namespace

int main() {
  testInvalidPeriodsFaultAtConstruction();
  testMaximumPeriodIsAccepted();
  testFirstDeadlineAndEarlyService();
  testLateServiceSkipsRatherThanBursts();
  testServiceJustBeforeFollowingSlot();
  testSequentialPhaseAndCumulativeCounts();
  testTimestampRollover();
  testMultiSlotLatenessAcrossTimestampRollover();
  testDiagnosticCountersWrapModulo();
  testCorruptModelsFaultAndStayFaulted();
  std::cout << "All sample-schedule tests passed\n";
  return 0;
}

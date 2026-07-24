#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>

#include "one_pole_filter.h"

namespace {

void expect(bool condition, const char* message) {
  if (!condition) {
    std::cerr << "FAIL: " << message << '\n';
    std::exit(1);
  }
}

bool near(double actual, double expected, double tolerance = 1e-12) {
  return std::fabs(actual - expected) <= tolerance;
}

void testCoefficientValidation() {
  const double invalid_values[] = {
      0.0,
      -0.1,
      1.0001,
      std::numeric_limits<double>::infinity(),
      std::numeric_limits<double>::quiet_NaN()};

  for (double alpha : invalid_values) {
    const auto model = giga_learning::makeOnePoleFilter(alpha);
    expect(model.state == giga_learning::OnePoleFilterState::Fault,
           "invalid alpha must fault construction");
    expect(model.fault ==
               giga_learning::OnePoleFilterFault::InvalidCoefficient,
           "invalid alpha must name InvalidCoefficient");
  }

  expect(giga_learning::makeOnePoleFilter(0.0001).state ==
             giga_learning::OnePoleFilterState::Ready,
         "positive alpha below one must be accepted");
  expect(giga_learning::makeOnePoleFilter(1.0).state ==
             giga_learning::OnePoleFilterState::Ready,
         "alpha one must be accepted");
}

void testFirstSampleInitializesWithoutZeroRamp() {
  const auto initial = giga_learning::makeOnePoleFilter(0.25);
  const auto step = giga_learning::updateOnePoleFilter(initial, 400.0);
  expect(step.status == giga_learning::OnePoleFilterStepStatus::Accepted,
         "finite first sample must be accepted");
  expect(step.has_output, "first accepted sample must produce output");
  expect(near(step.output, 400.0),
         "first output must equal input rather than ramp from zero");
  expect(step.model.initialized, "first sample must initialize history");
  expect(step.model.accepted_sample_count == 1,
         "first sample must increment accepted count");
}

void testKnownStepResponse() {
  auto model = giga_learning::makeOnePoleFilter(0.25);
  auto step = giga_learning::updateOnePoleFilter(model, 0.0);
  model = step.model;

  step = giga_learning::updateOnePoleFilter(model, 100.0);
  expect(near(step.output, 25.0), "first 100-unit step must reach 25");
  model = step.model;

  step = giga_learning::updateOnePoleFilter(model, 100.0);
  expect(near(step.output, 43.75),
         "second 100-unit step must reach 43.75");
  model = step.model;

  step = giga_learning::updateOnePoleFilter(model, 100.0);
  expect(near(step.output, 57.8125),
         "third 100-unit step must follow the recurrence");
}

void testBoundaryCoefficientOneTracksInput() {
  auto model = giga_learning::makeOnePoleFilter(1.0);
  auto step = giga_learning::updateOnePoleFilter(model, 12.0);
  model = step.model;
  step = giga_learning::updateOnePoleFilter(model, -4.0);
  expect(near(step.output, -4.0), "alpha one must track each accepted input");
}

void testInvalidInputPreservesNumericState() {
  auto model = giga_learning::makeOnePoleFilter(0.5);
  model = giga_learning::updateOnePoleFilter(model, 20.0).model;

  const auto rejected = giga_learning::updateOnePoleFilter(
      model, std::numeric_limits<double>::quiet_NaN());
  expect(rejected.status ==
             giga_learning::OnePoleFilterStepStatus::InputRejected,
         "nonfinite input must be rejected");
  expect(rejected.has_output && near(rejected.output, 20.0),
         "rejection may expose but must not change prior estimate");
  expect(rejected.model.initialized == model.initialized &&
             near(rejected.model.estimate, model.estimate),
         "rejection must preserve numeric history");
  expect(rejected.model.accepted_sample_count ==
             model.accepted_sample_count,
         "rejection must not increment accepted count");
  expect(rejected.model.rejected_sample_count == 1,
         "rejection must increment its diagnostic count");

  const auto infinity = giga_learning::updateOnePoleFilter(
      rejected.model, std::numeric_limits<double>::infinity());
  expect(infinity.model.rejected_sample_count == 2,
         "each rejected input must be observable");
}

void testResetPreservesOnlyConfiguration() {
  auto model = giga_learning::makeOnePoleFilter(0.3);
  model = giga_learning::updateOnePoleFilter(model, 10.0).model;
  model = giga_learning::updateOnePoleFilter(
      model, std::numeric_limits<double>::quiet_NaN()).model;

  const auto reset = giga_learning::resetOnePoleFilter(model);
  expect(reset.state == giga_learning::OnePoleFilterState::Ready,
         "valid reset must remain ready");
  expect(near(reset.alpha, 0.3), "reset must preserve alpha");
  expect(!reset.initialized && reset.estimate == 0.0,
         "reset must clear dynamic history");
  expect(reset.accepted_sample_count == 0 &&
             reset.rejected_sample_count == 0,
         "reset must clear diagnostics");
}

void testStateFaultPairMutationsCannotRunOrReset() {
  auto contradictory = giga_learning::makeOnePoleFilter(0.5);
  contradictory =
      giga_learning::updateOnePoleFilter(contradictory, 12.0).model;
  contradictory.rejected_sample_count = 3U;
  contradictory.fault =
      giga_learning::OnePoleFilterFault::InvalidCoefficient;

  const auto update =
      giga_learning::updateOnePoleFilter(contradictory, 100.0);
  expect(update.status ==
             giga_learning::OnePoleFilterStepStatus::Faulted &&
             !update.has_output,
         "Ready paired with a fault must not update");
  expect(update.model.state ==
             giga_learning::OnePoleFilterState::Fault &&
             update.model.fault == contradictory.fault,
         "a named fault on a contradictory Ready model must latch");
  expect(update.model.initialized == contradictory.initialized &&
             near(update.model.estimate, contradictory.estimate) &&
             update.model.accepted_sample_count ==
                 contradictory.accepted_sample_count &&
             update.model.rejected_sample_count ==
                 contradictory.rejected_sample_count,
         "pair validation must not mutate filter history or counters");

  const auto reset = giga_learning::resetOnePoleFilter(contradictory);
  expect(reset.state == giga_learning::OnePoleFilterState::Fault &&
             reset.fault == contradictory.fault,
         "Ready paired with a named fault must not reset");
  expect(reset.initialized == contradictory.initialized &&
             near(reset.estimate, contradictory.estimate) &&
             reset.accepted_sample_count ==
                 contradictory.accepted_sample_count &&
             reset.rejected_sample_count ==
                 contradictory.rejected_sample_count,
         "refused reset must preserve evidence");
}

void testUnnamedFaultNormalizesAndFirstFaultLatches() {
  auto unnamed = giga_learning::makeOnePoleFilter(0.5);
  unnamed.state = giga_learning::OnePoleFilterState::Fault;
  unnamed.initialized = true;
  unnamed.estimate = 7.0;
  unnamed.accepted_sample_count = 4U;

  const auto update = giga_learning::updateOnePoleFilter(unnamed, 9.0);
  expect(update.model.state == giga_learning::OnePoleFilterState::Fault &&
             update.model.fault ==
                 giga_learning::OnePoleFilterFault::InvalidState,
         "Fault paired with None must normalize to InvalidState");
  expect(update.model.accepted_sample_count == 4U &&
             near(update.model.estimate, 7.0),
         "normalizing an unnamed fault must preserve evidence");

  const auto reset = giga_learning::resetOnePoleFilter(unnamed);
  expect(reset.state == giga_learning::OnePoleFilterState::Fault &&
             reset.fault ==
                 giga_learning::OnePoleFilterFault::InvalidState,
         "reset must also normalize Fault paired with None");
  expect(reset.initialized && near(reset.estimate, 7.0) &&
             reset.accepted_sample_count == 4U,
         "normalizing reset must not clear dynamic state");

  auto first_fault = giga_learning::makeOnePoleFilter(0.5);
  first_fault.state = giga_learning::OnePoleFilterState::Fault;
  first_fault.fault =
      giga_learning::OnePoleFilterFault::InvalidCoefficient;
  first_fault.estimate =
      std::numeric_limits<double>::infinity();

  const auto latched_update =
      giga_learning::updateOnePoleFilter(first_fault, 1.0);
  expect(latched_update.model.fault == first_fault.fault,
         "later corruption must not erase a named first fault");
  const auto latched_reset =
      giga_learning::resetOnePoleFilter(first_fault);
  expect(latched_reset.fault == first_fault.fault,
         "reset validation must preserve a named first fault");
}

void testStoredEstimateMustAlwaysBeFinite() {
  auto uninitialized = giga_learning::makeOnePoleFilter(0.5);
  uninitialized.estimate =
      std::numeric_limits<double>::quiet_NaN();

  const auto update =
      giga_learning::updateOnePoleFilter(uninitialized, 10.0);
  expect(update.status ==
             giga_learning::OnePoleFilterStepStatus::Faulted &&
             update.model.fault ==
                 giga_learning::OnePoleFilterFault::NumericalFailure,
         "nonfinite stored estimate must fault before initialization too");
  expect(!update.model.initialized &&
             update.model.accepted_sample_count == 0U,
         "corrupt uninitialized history must not accept input");

  const auto reset = giga_learning::resetOnePoleFilter(uninitialized);
  expect(reset.state == giga_learning::OnePoleFilterState::Fault &&
             reset.fault ==
                 giga_learning::OnePoleFilterFault::NumericalFailure,
         "reset must not erase a nonfinite uninitialized estimate");
  expect(!reset.initialized && std::isnan(reset.estimate),
         "refused reset must preserve the corrupt value for diagnosis");
}

void testCorruptModelsFaultAndLatch() {
  auto invalid_state = giga_learning::makeOnePoleFilter(0.5);
  invalid_state.state = static_cast<giga_learning::OnePoleFilterState>(99);
  auto step = giga_learning::updateOnePoleFilter(invalid_state, 1.0);
  expect(step.model.fault ==
             giga_learning::OnePoleFilterFault::InvalidState,
         "unknown state must fault");

  auto invalid_alpha = giga_learning::makeOnePoleFilter(0.5);
  invalid_alpha.alpha = 0.0;
  step = giga_learning::updateOnePoleFilter(invalid_alpha, 1.0);
  expect(step.model.fault ==
             giga_learning::OnePoleFilterFault::InvalidCoefficient,
         "corrupt coefficient must fault");

  auto invalid_estimate = giga_learning::makeOnePoleFilter(0.5);
  invalid_estimate.initialized = true;
  invalid_estimate.estimate =
      std::numeric_limits<double>::infinity();
  step = giga_learning::updateOnePoleFilter(invalid_estimate, 1.0);
  expect(step.model.fault ==
             giga_learning::OnePoleFilterFault::NumericalFailure,
         "nonfinite stored estimate must fault");

  const auto latched = giga_learning::updateOnePoleFilter(step.model, 2.0);
  expect(latched.model.fault == step.model.fault,
         "first filter fault must latch");
  expect(latched.status ==
             giga_learning::OnePoleFilterStepStatus::Faulted,
         "faulted model must reject later work");
  expect(giga_learning::resetOnePoleFilter(latched.model).state ==
             giga_learning::OnePoleFilterState::Fault,
         "reset must not hide a configuration/internal fault");
}

void testDiagnosticCountersWrapModulo() {
  auto accepted_model = giga_learning::makeOnePoleFilter(0.5);
  accepted_model.accepted_sample_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto accepted =
      giga_learning::updateOnePoleFilter(accepted_model, 1.0);
  expect(accepted.model.accepted_sample_count == 0,
         "accepted counter must wrap modulo 2^32");

  auto rejected_model = giga_learning::makeOnePoleFilter(0.5);
  rejected_model.rejected_sample_count =
      std::numeric_limits<std::uint32_t>::max();
  const auto rejected = giga_learning::updateOnePoleFilter(
      rejected_model, std::numeric_limits<double>::quiet_NaN());
  expect(rejected.model.rejected_sample_count == 0,
         "rejected counter must wrap modulo 2^32");
}

}  // namespace

int main() {
  testCoefficientValidation();
  testFirstSampleInitializesWithoutZeroRamp();
  testKnownStepResponse();
  testBoundaryCoefficientOneTracksInput();
  testInvalidInputPreservesNumericState();
  testResetPreservesOnlyConfiguration();
  testStateFaultPairMutationsCannotRunOrReset();
  testUnnamedFaultNormalizesAndFirstFaultLatches();
  testStoredEstimateMustAlwaysBeFinite();
  testCorruptModelsFaultAndLatch();
  testDiagnosticCountersWrapModulo();
  std::cout << "All one-pole-filter tests passed\n";
  return 0;
}

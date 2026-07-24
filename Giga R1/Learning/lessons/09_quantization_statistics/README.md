# Lesson 09 — Quantization and finite-batch statistics

## Main question

What can one finite batch honestly show about quantized raw ADC codes?

This lesson adds one primary concern: **finite-batch evidence**. A command takes
exactly 256 validated A0 readings in the normal path, checks the quantized-code
model, accumulates transparent descriptive statistics, and reports only after
acquisition finishes. It does not assign a sampling period, convert codes to
volts, calibrate error, filter data, or claim effective resolution.

Previous: [Lesson 08 — ADC observer](../08_adc_observer/README.md).

## Hardware and prerequisites

- complete the preceding analog-input observer lesson;
- retain the A0 potentiometer circuit from the
  [Stage 2 hardware guide](../../docs/stage-2-hardware.md);
- complete the Stage 0/1 physical gate before treating new board observations
  as course evidence;
- optionally use a DMM to record the A0 voltage independently.

Disconnect board power before touching the potentiometer, A0, 3V3, GND, or an
instrument lead. Nothing in this circuit connects to 5 V, VIN, AREF, a DAC, or
a digital output.

## Predict before running

1. How many distinct codes exist with a 12-bit presentation width, and what is
   the largest code?
2. If 256 readings at an unmoving input are not identical, did the ADC somehow
   gain or lose nominal bits?
3. Can a small standard deviation prove that the mean code is accurate?
4. Why does the sketch print no sample lines while the batch is being acquired?
5. What should `s` print before any batch has completed?
6. If the 257th sample is accidentally offered to a completed 256-sample model,
   should it silently extend the batch, begin another batch, or expose a fault?

Write down answers before running the tests or uploading the sketch.

## Architecture

```text
hardware / core adapter            hardware-free policies

A0 -> analogRead() -> signed int -> validateAdcSample()
                                         |
                                         v
                                  trusted code/status
                                         |
                                         v
                                  observeSample()
                                  fixed Batch model
                                         |
                           exactly 256 valid observations
                                         |
                                         v
                               summarizeSampleBatch()
                                         |
                                         v
                              one Serial result line
```

The `.ino` file owns A0, the global Arduino read-resolution setting, command
dispatch, and Serial output. `adc_sample.cpp` owns the signed-API validation
boundary. `sample_batch.cpp` owns batch state and arithmetic but has no Arduino
calls, pin names, clock, Serial output, allocation, or hidden samples.

The acquisition loop is deliberately tight and bounded. It performs no
per-sample printing. That reduces one obvious observer inside the batch, but it
does **not** create a fixed sampling cadence. Periodic sampling and timestamp
evidence are a separate lesson.

## The 12-bit code contract

The sketch explicitly calls:

```cpp
analogReadResolution(12);
```

That establishes the course-facing result range for this build:

```text
number of codes = 2^12 = 4096
minimum code    = 0
maximum code    = 2^12 - 1 = 4095
```

The explicit call matters because ArduinoCore-mbed 4.6.0 initializes its
classic `analogRead()` presentation width to 10 bits even though the GIGA's
variant declares a 12-bit ADC resolution. A requested width is an API contract
for returned numbers; it is not by itself evidence of accuracy or effective
resolution.

`analogRead()` returns a signed `int`. The adapter does not cast it directly to
an unsigned code. `validateAdcSample()` first requires a resolution from 1
through 16 bits, treats a negative reading as a read failure, and rejects any
nonnegative value above the selected maximum. Only `Valid` results enter a
batch.

## Quantization bin width is not endpoint scaling

In an ideal uniform 12-bit quantizer spanning an assumed voltage range
`V_span`, one quantization bin has width:

```text
ideal bin width = V_span / 4096
```

Ideal code `k` represents a bin bounded conceptually by:

```text
k * V_span / 4096  through  (k + 1) * V_span / 4096
```

Real endpoint behavior needs qualifications for saturation and converter
errors. In contrast, this common display formula:

```text
display voltage = code * V_span / 4095
```

maps code 0 to one endpoint and code 4095 to the other. Its adjacent displayed
values are separated by `V_span / 4095`, which is **not** the ideal quantizer's
`V_span / 4096` bin width. Both formulas can be useful when their meanings are
named; silently calling them the same “resolution” is an off-by-one model
error.

This lesson reports codes, not volts. The active ADC reference is not assumed
to be exactly 3.300000 V, and no calibration evidence exists yet.

## Four claims that must stay separate

| Term | Meaning in this lesson | What the batch cannot prove |
|---|---|---|
| nominal resolution | selected code width; 4096 possible 12-bit codes | accuracy or useful information in every bit |
| precision/repeatability | how tightly repeated results cluster under this run's conditions | closeness to the physical voltage |
| noise/spread | variation represented by min/max, peak-to-peak, and standard deviation | its complete source, spectrum, or worst case |
| accuracy | closeness to an independent reference after a declared conversion model | cannot be established from codes alone |
| effective resolution | useful measured resolution under a specified method and signal | cannot be inferred merely from changing low bits |

Calculating a formal effective number of bits requires a declared method,
appropriate stimulus, and more evidence than this static finite batch. The
lesson intentionally refuses to print a casual ENOB value.

## Batch state and failure policy

`SampleBatch` is a pure value model. Every call receives the complete current
value and returns the complete next value.

| State | Meaning | Allowed next action |
|---|---|---|
| `Empty` | no acquisition has begun | call `beginSampleBatch()` |
| `Collecting` | between zero and target valid samples are accumulated | offer one validated sample |
| `Complete` | count equals the exact target | summarize; do not add another sample |
| `Fault` | the first model/input contract failure is latched | inspect or explicitly reset/begin again |

The policies are deliberate:

- target count must be from 1 through 4096;
- the lesson target is exactly 256;
- an invalid sample faults the in-progress batch rather than being retried or
  hidden;
- a partial batch has status `Incomplete` and no numeric summary;
- a sample offered after `Complete` faults instead of changing the population;
- a fault preserves its first reason;
- every state/fault pairing is checked before it can advance or be summarized;
- zero-count fields must all be zero, while nonempty extrema, sum, and squared
  sum must describe a mathematically coherent bounded population;
- a malformed public value becomes `Fault/InvalidModel` and never reaches
  accumulator addition or floating-point summary code;
- reset returns every statistic and state field to `Empty`;
- a failed hardware attempt does not erase the sketch's last completed batch;
- `s` before any completion reports `NO_COMPLETED_BATCH`, not zeros presented
  as observations.

All long-lived lesson-owned state is statically allocated. Diagnostic counters
and the completed-batch number are `uint32_t` values that wrap modulo 2^32; no
control decision depends on their ordering.

## Statistics and bounded arithmetic

For the complete finite population of `N` readings `x[i]`, the module reports:

```text
minimum       = smallest observed code
maximum       = largest observed code
peak-to-peak  = maximum - minimum
mean          = sum(x[i]) / N
population variance = sum(x[i]^2) / N - mean^2
population standard deviation = sqrt(population variance)
```

The variance divides by `N`, not `N - 1`, because the result describes every
member of this recorded finite batch. It is not presented as an unbiased
estimate of an unlimited population.

The model stores a `uint64_t` sum and sum of squares. Its public maximum is 4096
samples and each accepted code is at most 65535. Therefore the largest possible
values are:

```text
sum maximum            = 4096 * 65535
                       = 268,431,360
sum-of-squares maximum = 4096 * 65535 * 65535
                       = 17,591,649,177,600
```

Both are far below `UINT64_MAX = 18,446,744,073,709,551,615`. Compile-time
assertions guard the relationship and the native test executes the complete
4096-sample, 65535-code case. Before addition or summary, model checks also
require the recorded extrema to be observed values, bound both accumulators by
those extrema, and enforce `N * sum(x^2) >= sum(x)^2`. These products are
separately proven to fit in `uint64_t`. The final conversion to `double` occurs
only when a coherent complete batch is summarized.

## Code tour and ownership

| Function/component | Responsibility and effects |
|---|---|
| `validateAdcSample()` | pure signed-result and selected-range validation |
| `makeEmptySampleBatch()` | returns the deterministic no-batch model |
| `beginSampleBatch()` | validates target and returns a fresh collecting model |
| `observeSample()` | pure one-sample state transition, extrema, and accumulator update |
| `summarizeSampleBatch()` | exposes statistics only for a coherent complete model |
| `acquireAndReportBatch()` | owns the bounded 256-read hardware region, commits only a complete result, then reports |
| `printCompletedSummary()` | formats existing evidence; it acquires no samples |
| `handleCommand()` | owns the byte protocol and invalid-command counter |
| `setup()` | bounds the Serial wait, owns read resolution, performs the separately labeled warm-up, and prints configuration |
| `loop()` | dispatches at most one ordinary command byte per pass |

In the pinned core, the first classic read of A0 lazily creates and retains an
Mbed `AnalogIn` object. `setup()` therefore performs one named `WARMUP` read
after configuring 12-bit presentation. That raw result is visible but excluded
from every batch. The warm-up separates one-time software initialization; it is
not calibration and does not promise that later readings are more accurate.

## Run native tests first

Run the lesson target from the repository root:

```sh
make -C "Giga R1/Learning" test-quantization
```

The target expands to this transparent direct compile/run sequence:

```sh
mkdir -p /tmp/giga-lesson09-tests
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  -I"Giga R1/Learning/lessons/09_quantization_statistics" \
  "Giga R1/Learning/lessons/09_quantization_statistics/adc_sample.cpp" \
  "Giga R1/Learning/lessons/09_quantization_statistics/sample_batch.cpp" \
  "Giga R1/Learning/lessons/09_quantization_statistics/host_tests/quantization_statistics_tests.cpp" \
  -o /tmp/giga-lesson09-tests/quantization_statistics_tests
/tmp/giga-lesson09-tests/quantization_statistics_tests
```

The tests cover:

- invalid bit widths, signed read failure, zero, exact maximum, and one past
  maximum;
- invalid target counts, a sample before start, invalid samples, and a latched
  first fault;
- incomplete-summary refusal, exact-target completion, and a sample after
  completion;
- constant data and the known `1, 2, 3, 4` population;
- the maximum 4096-sample 16-bit accumulator case;
- field-by-field mutations of Empty, Collecting, Complete, and Fault models,
  including impossible extrema, accumulators, state/fault pairs, and enum
  values; and
- explicit reset from complete and faulted states.

Read the tests as executable traces before changing the implementation.

## Build and operate on GIGA

Compile with the pinned board target:

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/09_quantization_statistics"
```

Open Serial Monitor at 115200 baud. Startup reports configuration and a
separately labeled warm-up line. Commands are:

| Byte | Action |
|---|---|
| `b` | acquire one tight batch of exactly 256 valid A0 readings in the normal path, then report it |
| `s` | repeat the last completed summary without reading A0 |
| `?` | print help |
| CR or LF | ignore |
| anything else | increment and report `invalid_commands` |

A successful result has this shape; bracketed fields are observations to fill
from the board, not expected values:

```text
BATCH_RESULT source=NEW_BATCH batch=1 count=256 min_code=[measured] max_code=[measured] peak_to_peak_codes=[measured] mean_code=[measured] population_stddev_codes=[measured]
```

If a signed Arduino result fails validation, acquisition stops without printing
inside the tight loop. The one post-loop diagnostic preserves the first raw
signed result and its canonical adapter status:

```text
BATCH_FAULT fault=INVALID_SAMPLE accepted_count=[0..255] target_count=256 first_rejected_raw_result=[signed int] first_rejected_adc_status=[READ_ERROR|OUT_OF_RANGE|INVALID_RESOLUTION] last_completed_preserved=true
```

`NA` in both rejected-ADC fields means the batch model itself faulted without
an ADC result being rejected. The sketch never substitutes zero for missing
evidence, and a failed attempt never overwrites the last complete summary.

The sketch retains only aggregate statistics, not 256 individual readings. It
therefore cannot reconstruct ordering, detect periodic patterns, or produce a
time series after the fact.

## Physical evidence to record

Choose and document three input conditions, for example near GND, near
midscale, and near the upper part of the allowed range. Do not force the wiper
against a mechanical endpoint solely to obtain a preferred code.

For each condition:

1. record DMM voltage if a meter is available;
2. predict the approximate code region while naming the assumed reference;
3. run at least three separate `b` commands;
4. copy every complete result without averaging the batches together yet;
5. use `s` once and confirm it repeats rather than reacquires;
6. compare mean, peak-to-peak spread, and population standard deviation;
7. record what changed when the potentiometer and wiring were nominally
   untouched.

Do not turn those observations into a voltage-accuracy specification. Lesson
11 calibration will require independent reference points and held-out
validation after Lesson 10 first gives continuing samples explicit time
ownership.

## Observer and inference limits

- There is no requested sampling period and no timestamp per conversion.
- “Tight” means only that lesson code performs consecutive synchronous reads
  without per-sample Serial calls.
- ADC conversion time, interrupts, runtime activity, and core implementation
  determine the unknown spacing.
- The result line is printed after the batch, so its cost is outside that batch
  but can delay the next command.
- Adjacent samples may be correlated; 256 readings are not automatically 256
  independent observations.
- A static batch cannot reveal a noise spectrum, rare behavior, long-term
  drift, or a worst-case bound.
- Min/max and standard deviation summarize different aspects of the one
  recorded population; neither replaces the raw sequence that this lesson
  deliberately does not retain.
- A floating or miswired input can still yield values inside 0–4095. Software
  range validation proves code representation, not electrical trustworthiness.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| no startup or warm-up line | upload/USB/Serial | return to the known-good board checkout and verify port and monitor settings |
| `first_rejected_adc_status=READ_ERROR` or `OUT_OF_RANGE` | adapter/core/configuration | preserve the signed `first_rejected_raw_result`, then confirm A0 and the explicit 12-bit setup before changing statistics |
| `fault=INVALID_MODEL` | damaged state or implementation contract | preserve the whole diagnostic and run the native mutation tests; do not summarize or continue the model |
| batch faults before 256 | validation or batch contract | inspect `fault`, `accepted_count`, and both first-rejected fields; do not retry silently |
| `s` says no completed batch | expected command state or prior batch fault | issue `b`, require a complete result, then retry `s` |
| mean changes strongly while knob appears still | electrical input/reference/environment | power off, inspect the circuit, then compare DMM evidence and repeated batches |
| very small spread but wrong voltage expectation | accuracy/reference-model error | do not reinterpret repeatability as accuracy; retain the mismatch for calibration |
| many invalid commands after using Serial Monitor | line-ending or typed-byte mismatch | CR/LF are ignored; check the exact sent character and decimal error report |

## Exercises

1. **Bin arithmetic:** for an explicitly assumed 3.3 V span, calculate ideal
   bin width using 4096 and endpoint-display spacing using 4095. Explain why the
   numbers differ before using either.
2. **Executable trace:** change a native test to the sequence `2, 2, 6, 10` and
   calculate mean, variance, and standard deviation by hand first.
3. **Resolution:** make a temporary 10-bit variant. Update the declared code
   contract and validator use together; predict how means and spreads rescale.
4. **Boundary fault:** change the target test to 256 samples, then deliberately
   offer sample 257 and identify the latched fault without looking at the
   implementation.
5. **Partial-data temptation:** temporarily expose partial extrema from a
   collecting batch, then explain why labeling them as a completed 256-sample
   result would be false evidence.
6. **Observer experiment:** in a throwaway copy, print every raw reading. Do not
   compare the two batches as though their acquisition conditions were
   identical; list every changed boundary.
7. **Fault injection:** pass a forged `Valid` code of 65536 in a host test and
   verify that the batch defends its own 16-bit accumulator contract.

Restore the checked-in behavior after every deliberate fault.

## Completion gate

Complete this lesson only when you can:

- distinguish 4096 bins, maximum code 4095, ideal bin width, and endpoint
  display spacing without looking at this page;
- explain resolution, precision, noise, accuracy, and effective resolution as
  separate claims;
- draw the complete A0-to-summary data flow and identify all state owners;
- explain the warm-up boundary and every batch state/fault policy;
- derive the accumulator bounds and the population-statistics formulas;
- pass all native tests and compile the sketch for the pinned GIGA core;
- record multiple complete physical batches under declared conditions;
- demonstrate that `s` does not acquire new data and that invalid bytes are
  counted; and
- make one test-first change without requesting a replacement implementation.

A finite batch is evidence about that finite batch. It is not a calibrated
voltage, a timing characterization, an ENOB result, or a worst-case guarantee.

Next: [Lesson 10 — Periodic analog sampling](../10_periodic_analog_sampling/README.md).

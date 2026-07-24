# Lesson 12 — Stateful digital filtering

## Main question

How does a stateful filter reduce sample-to-sample variation, and what response
delay and failure policy does that state introduce?

Lessons 08–11 established signed ADC validation, finite-sample statistics, an
anchored schedule, and calibrated units. This lesson adds one primary concern:
a first-order recursive filter whose history, initialization, rejected inputs,
faults, and reset behavior are explicit.

> The repository has compile and native-test evidence for this lesson, not a
> physical GIGA run. Every example row and response estimate below is a model to
> test, not a recorded hardware claim.

## Hardware and prerequisites

- complete Lessons 08–11;
- keep the protected potentiometer circuit from the
  [Stage 2 hardware guide](../../docs/stage-2-hardware.md);
- leave AREF unconnected and keep A0 between GND and 3.3 V; and
- retain the calibration records and uncertainty notes from Lesson 11.

The sketch uses A0, requests 12-bit ADC output, and services an anchored
20,000 µs schedule. The checked-in `ACTIVE_CALIBRATION` is still the nominal
0–4095 to 0–3,300,000 µV model and is labeled `NOMINAL_CONFIG`:

```cpp
constexpr bool CALIBRATION_IS_MEASURED = false;
constexpr LinearCalibration ACTIVE_CALIBRATION{
    0, 4095, 0, 3300000};
```

Replace all four calibration fields with your Lesson 11 fit evidence before
setting the flag true. Filtering a nominal conversion does not turn it into a
measured calibration.

## Predict before running

1. With `alpha = 0.2`, how much of a sudden input change reaches the output on
   the first accepted post-change sample?
2. Why does the first accepted sample initialize the estimate instead of being
   blended with an invented zero?
3. If three schedule slots are missed and then one real sample is acquired,
   how many times should the filter recurrence run?
4. Should an invalid ADC return or invalid calibration repeat the previous
   filtered value as though a new measurement occurred?
5. Does reducing steady spread prove the filtered signal is closer to truth?
6. After command `r`, which counters and state should reset, and which timing
   evidence should remain?

Write the answers and an expected 10-sample step sequence before uploading.

## Architecture and ordering

```text
low 32 bits of micros()
          |
          v
anchored schedule policy
   |             |
 early        due or late
   |             |
 no work      count old slots as missed
                 |
                 v
          one real A0 conversion
                 |
          signed ADC validation
            |           |
         invalid      valid code
            |           |
       no filter     active calibration
                        |          |
                     invalid    value + status
                        |          |
                   no filter   one-pole update
                                     |
                          completed observation snapshot
                                     |
                              Serial CSV afterward
```

The order is deliberate:

1. the schedule authorizes at most one real acquisition;
2. the signed ADC boundary either produces a trusted code or stops the data
   path;
3. calibration converts that code to integer microvolts or stops the path;
4. exactly one valid calibrated value can update the filter;
5. required work finishes and its duration is captured; then Serial formats
   the immutable observation.

An older missed slot is a counter, not a value. The program never invents an
ADC result, calibrated value, or filter update for a time at which no
conversion occurred.

## The one-pole recurrence

After initialization, the production filter computes:

```text
y[n] = (1 - alpha) y[n-1] + alpha x[n]

equivalently:

y[n] = y[n-1] + alpha (x[n] - y[n-1])
```

Here `x[n]` is the next accepted calibrated value in microvolts and `y[n]` is
the new filtered estimate. With `alpha = 0.2`, the update retains 80% of the
previous estimate and admits 20% of the new difference.

The first accepted value uses a separate rule:

```text
y[0] = x[0]
```

There is no physical evidence for a zero starting voltage, so ramping from zero
would create a startup transient from software fiction. Command `r` clears
history; the next accepted value again initializes directly.

`alpha` is validated as finite and in `0 < alpha <= 1`. At the boundary
`alpha = 1`, every accepted output equals its input and no smoothing remains.
Zero, negative, greater-than-one, infinity, and NaN coefficients fault model
construction.

## Approximate 63% and 90% response

Assume the filter is settled at an old constant input and the input changes
instantaneously to a new constant value. After `n` accepted post-step updates,
the fraction of the change completed is:

```text
completed fraction = 1 - (1 - alpha)^n
                   = 1 - 0.8^n       when alpha = 0.2
```

| Accepted post-step updates | Completed fraction | Interpretation |
|---:|---:|---|
| 1 | 20.0% | first recursive move toward the new value |
| 4 | 59.0% | still below the familiar 63% point |
| 5 | 67.2% | now above 63% |
| 10 | 89.3% | just below 90% |
| 11 | 91.4% | now above 90% |

Solving the equation continuously in sample count puts 63% at about 4.5
updates and 90% at about 10.3 updates. The actual discrete output exists only
at integer updates, so “five samples to roughly one time constant” and “about
eleven samples to 90%” are useful predictions, not exact threshold rows.

At an uninterrupted 20 ms period those counts correspond roughly to 90 ms and
206 ms by continuous interpolation, or to the surrounding real samples at
about 100 ms and 220 ms. This translation requires all the assumptions below:

- the input step occurs at a known position relative to a sample;
- every due acquisition, ADC validation, and calibration succeeds;
- no slots are skipped; and
- the physical input moves much faster than the filter response.

A hand-turned potentiometer rarely provides an ideal step, so use the raw and
calibrated columns to describe the input that actually occurred.

## Sample-domain response versus wall time

The recurrence advances in **accepted-sample count**, not scheduled-slot count
and not wall-clock time.

```text
three older slots missed        one newest real acquisition
|          |          |                     |
no x[n]    no x[n]    no x[n]          one valid x[n]
|          |          |                     |
zero updates                                one update
```

The anchored scheduler retains the requested phase and reports lateness and
misses. It deliberately does not call the filter repeatedly to “catch up.” An
invalid ADC result or invalid calibration also performs zero filter updates.
Consequently, ten accepted updates always have the same recurrence meaning,
but reaching them can take longer than 200 ms of wall time.

Lateness does not change `alpha`; this is a fixed-per-sample filter rather than
a continuous-time filter that recomputes its coefficient from actual elapsed
time. If strongly variable sample intervals become a requirement, that is a
different model whose time dependence must be designed and tested explicitly.

## Why calibration precedes filtering

The filter state is stored in microvolts so its estimate has the same declared
unit as the application value. Each raw code is independently validated and
calibrated before entering history. Explicit calibration clamp status is
therefore decided per real input sample.

Filtering raw code first and applying a fixed affine mapping later can be
mathematically equivalent only under narrower assumptions: no clamping,
unchanged coefficients, matching initialization, and compatible rounding.
Those assumptions do not hold automatically. Calibration-first gives the
state one semantic unit and prevents an invalid configuration from accepting
new history.

`CLAMPED_LOW` and `CLAMPED_HIGH` are valid, explicit calibration results, so
their endpoint microvolt values do update the filter. `INVALID_CALIBRATION`
does not. The CSV keeps the clamp status beside the value so a flattened output
cannot silently masquerade as sensor behavior.

The filtered estimate is a `double` and is printed to three decimal places in
microvolts. Fractional display digits are arithmetic representation; they do
not manufacture sub-microvolt sensor accuracy.

## Filter state, failure, and reset policy

| Field | Owner and policy |
|---|---|
| `alpha` | validated construction setting; preserved by a valid reset |
| `initialized` | false until the first accepted value; cleared by reset |
| `estimate` | always finite, even before initialization; changes only on an accepted finite update; cleared by reset |
| `accepted_sample_count` | increments once per numeric update, modulo 2^32; cleared by reset |
| `rejected_sample_count` | counts nonfinite filter inputs, modulo 2^32; cleared by reset |
| `state` / `fault` | valid pairs are `Ready`/`None` or `Fault`/a named non-`None` fault; the first named fault latches |

The pure module rejects a nonfinite input without changing its numeric history;
it increments only the rejection counter and may expose the prior estimate for
diagnosis. The sketch does not print that old estimate as a new row result:
`filtered_uv` is `NA` unless this row was accepted.

A nonfinite stored estimate (including while `initialized` is false), corrupt
state, invalid coefficient, or nonfinite computed result faults and latches the
model. `Ready` paired with a non-`None` fault cannot update or reset. `Fault`
paired with `None` is normalized to the named `INVALID_STATE` fault. If a named
fault already exists, later corruption cannot overwrite that first evidence.
Later updates remain faulted.
Command `r` calls the module's reset policy:

- a ready model with valid configuration clears history and the filter's two
  diagnostic counters, then increments the sketch's separate reset count;
- schedule position, missed slots, ADC/calibration counters, and command
  counters remain;
- a faulted model refuses reset so an internal/configuration failure cannot be
  hidden as an ordinary history reset.

Recovery from a latched filter fault requires correcting the source
configuration and reconstructing a validated model, normally by rebuilding and
restarting this lesson.

## CSV evidence and timing fields

The sketch emits:

```text
SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,lateness_us,missed_slots,total_missed_slots,raw_api_result,raw_code,adc_status,calibrated_uv,calibration_status,filtered_uv,filter_step_status,filter_fault,provenance
```

| Field group | Meaning |
|---|---|
| `sequence` | real acquisition-attempt count from the schedule model |
| `scheduled_us` | newest anchored slot assigned to this real acquisition |
| `service_start_us` | software timestamp captured before schedule and required pipeline work |
| `service_duration_us` | schedule, ADC, validation, calibration, and filter time; excludes row formatting/printing |
| `lateness_us` | service start minus the selected newest slot |
| `missed_slots` / `total_missed_slots` | older slots skipped now / cumulative modulo-2^32 total |
| `raw_api_result` | signed `analogRead()` return preserved even on failure |
| `raw_code` / `adc_status` | trusted code or `NA`, plus validation result |
| `calibrated_uv` / `calibration_status` | calibrated or clamped value, invalid/absent as `NA`, and explicit disposition |
| `filtered_uv` / `filter_step_status` | new accepted estimate or `NA`, and whether an update occurred |
| `filter_fault` | current latched filter fault after this row's attempted work |
| `provenance` | `NOMINAL_CONFIG` or learner-asserted `MEASURED_CONFIG` |

Example structure only:

```text
SAMPLE,1,120000,120004,45,4,0,0,2047,2047,VALID,1649597,CALIBRATED,1649597.000,ACCEPTED,NONE,NOMINAL_CONFIG
SAMPLE,2,140000,140006,42,6,0,0,2051,2051,VALID,1652821,CALIBRATED,1650241.800,ACCEPTED,NONE,NOMINAL_CONFIG
```

Those numbers are illustrative, not captured from a board. `service_start_us`
is not the STM32 ADC sample-and-hold aperture. The low 32 bits of `micros()` and
the schedule retain Lesson 10's rollover and half-range preconditions.

## Serial commands and observer effects

The command adapter runs after due acquisition/calibration/filter work and
handles at most one byte per `loop()` pass:

| Command | Effect |
|---|---|
| `s` | report schedule, adapter, calibration, filter, reset, and command counters |
| `r` | reset history only when the filter model/configuration is valid |
| `?` | print help |
| CR/LF | ignore |
| anything else | reject and count without changing schedule/filter state |

If a sample and command are both pending on one pass, the sample row is
completed and printed before the command is handled. A same-pass `r` therefore
resets after that row, and the next accepted sample reinitializes history.

Serial output is outside the recorded required-work duration, but it still
consumes time before later service points. USB buffering, host backpressure,
and status requests can therefore increase later lateness or misses. The CSV
fields expose this observer effect; they do not eliminate it.

## Run strict native tests

From the repository root:

```sh
mkdir -p /tmp/giga-r1-host-tests
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  -I"Giga R1/Learning/lessons/12_stateful_filtering" \
  "Giga R1/Learning/lessons/12_stateful_filtering/one_pole_filter.cpp" \
  "Giga R1/Learning/lessons/12_stateful_filtering/host_tests/one_pole_filter_tests.cpp" \
  -o /tmp/giga-r1-host-tests/one_pole_filter_tests
/tmp/giga-r1-host-tests/one_pole_filter_tests
```

The filter tests cover invalid coefficients, first-value initialization, a
known recurrence, `alpha = 1`, nonfinite input rejection without numeric-state
mutation, reset scope, state/fault-pair mutations, nonfinite stored estimates
before and after initialization, first-fault latching, and modulo counter wrap.

The ADC validator, anchored scheduler, and calibration files here are
byte-identical prerequisite snapshots from Lessons 08, 10, and 11. Run their
native suites too when changing pipeline behavior; a passing filter test does
not re-prove those policies. The copied scheduler therefore also accepts only
`Waiting`/`None` or `Fault`/a real named fault and latches `InvalidState` for a
corrupt pairing.

## Build and run

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/12_stateful_filtering"
```

Upload and open Serial Monitor at 115200 baud. Setup performs one labeled ADC
warm-up before constructing the schedule. In the pinned core that moves the
first-use `AnalogIn` allocation outside the scheduled stream; it is not a
calibration or accuracy step.

Startup reports the ADC bits, period, alpha, every calibration coefficient and
its validation, provenance, filter construction state, commands, and CSV
schema. Preserve those records with every data run.

## Noise-versus-latency evidence protocol

### 1. Steady-input run

1. Power off before inspecting or changing the potentiometer wiring.
2. Power on, verify configuration/provenance, then hold the potentiometer near
   midrange without touching it for at least 30 seconds.
3. Save all rows; do not delete late, missed, clamped, or invalid observations.
4. Analyze only rows whose ADC is `VALID`, calibration is calibrated/clamped,
   and filter step is `ACCEPTED`; report how many rows were excluded and why.
5. For `calibrated_uv` and `filtered_uv`, compute mean, minimum, maximum,
   peak-to-peak span, and sample standard deviation over the same accepted
   window.
6. Report maximum lateness, total missed slots, configuration provenance,
   board/core version, USB/host state, and run duration beside the statistics.

Reduced filtered spread in this finite run is evidence of smoothing under this
workload. It is not proof of improved absolute accuracy, independent noise, or
a universal effective-bit gain. Correlated drift can pass through a one-pole
filter, and bias can become smoother without becoming smaller.

### 2. Response run

1. Hold a low, non-endpoint potentiometer position until both calibrated and
   filtered columns appear settled; do **not** reset at the moment of the step.
2. Move rapidly to a higher non-endpoint position and hold it. A hand movement
   is an uncertain ramp, so retain raw/calibrated input rows.
3. Estimate old and new levels from steady windows rather than one convenient
   sample.
4. Compute the 63% and 90% thresholds between those levels.
5. Count `ACCEPTED` filter updates from the observed input transition to the
   first crossing of each threshold. Separately compute elapsed
   `scheduled_us` and wall-observed time.
6. Compare the counts with roughly 4.5 and 10.3 updates, then explain deviations
   using the actual input shape, quantization, calibration rounding, misses,
   lateness, and finite windows.

Repeat in the downward direction. An oscilloscope or externally switched input
could characterize a faster physical step, but must follow the Stage 2
grounding procedure and would be a different recorded setup.

Suggested evidence table:

| Run | Provenance | Accepted rows | Excluded rows/reasons | Calibrated span/stddev µV | Filtered span/stddev µV | Updates to 63% / 90% | Missed slots | Max lateness µs |
|---|---|---:|---|---|---|---|---:|---:|
| steady | | | | | | N/A | | |
| step up | | | | | | | | |
| step down | | | | | | | | |

## Observer and model limits

- The printed filter value is rounded for display; internal `double` state can
  contain more digits without implying more physical information.
- Serial cost is excluded from the current service duration but can disturb a
  later sample.
- `micros()` timestamps software boundaries, not the analog sample aperture.
- A hand-turned potentiometer does not generate an ideal mathematical step.
- The nominal calibration is a labeled assumption until replaced with measured
  Lesson 11 records.
- One-pole filtering does not distinguish desired slow motion from undesired
  slow drift.
- Theoretical white-noise reduction requires noise assumptions this lesson has
  not established.
- A finite run cannot prove worst-case latency, permanent stability, or a hard
  real-time bound.

## Code tour

| Component | Responsibility |
|---|---|
| `one_pole_filter.*` | pure coefficient validation, initialization, recurrence, counters, fault latch, and reset policy |
| `adc_sample.*` | byte-identical Lesson 08 signed-return boundary |
| `sample_schedule.*` | byte-identical Lesson 10 anchored newest-slot/skip policy |
| `linear_calibration.*` | byte-identical Lesson 11 validation, clamp, and affine mapping |
| `readValidatedSample()` | only function that touches the A0 ADC API |
| `acquireCalibrateAndFilter()` | compose the three data gates and commit each next filter model once |
| `PipelineObservation` | retain one completed row without doing presentation during required work |
| `printSampleRow()` | format timing, raw, calibrated, and filtered meanings into distinct fields |
| `resetFilterHistory()` | apply the narrow valid-history reset without resetting schedule evidence |
| `serviceOneCommand()` | consume at most one post-work command byte per pass |
| `loop()` | service schedule, perform at most one real pipeline update, freeze timing, then diagnose |

The filter module contains no Arduino vocabulary. Its production source is the
same source used by native tests; the sketch is an adapter/orchestrator rather
than a second implementation of the recurrence.

## Diagnose by layer

Disconnect power before changing wiring.

| Observation | Likely layer | First safe check |
|---|---|---|
| no startup/configuration | upload, port, baud, or USB | return to Lesson 00 and verify the selected port at 115200 baud |
| `READ_ERROR` or `OUT_OF_RANGE` | ADC adapter/validation | confirm A0, 12-bit setting, GIGA FQBN, and prerequisite validator before touching filter math |
| `INVALID_CALIBRATION` and `filtered_uv=NA` | active calibration record | inspect all four startup coefficients and named calibration fault; do not fall back silently |
| frequent `CLAMPED_LOW/HIGH` | input outside fit span | retain the rows and compare with Lesson 11 fit points before widening them |
| valid calibrated rows but `filter_step_status=FAULTED` | filter configuration/state/numerics | inspect `filter_fault`; `r` intentionally will not clear a latched fault |
| first filtered value jumps directly to input after boot or `r` | expected initialization policy | verify `filter_initialized` changed from 0 to 1; do not add an invented zero |
| filtered value moves more slowly than calibrated value | expected smoothing tradeoff | count accepted updates and compare with the recurrence before changing alpha |
| response takes longer in wall time than sample prediction | missed/invalid inputs or nonideal physical step | inspect missed slots, status fields, and actual calibrated input trajectory |
| steady filtered spread is smaller but offset remains | filter does not correct bias | compare with DMM/calibration evidence; smoothing and accuracy are different claims |
| misses increase after `s`, `?`, or a slow host | observer/transport | preserve timing fields and compare a declared low-diagnostic workload |
| `r` does not clear missed/ADC/calibration counters | expected reset scope | only filter history and its internal accepted/rejected counters reset |

An open or miswired analog input can still produce numerically valid codes.
Range checks and filters cannot replace the power-off wiring inspection.

## Exercises

1. **Hand recurrence:** starting from a settled `0 µV`, calculate the first
   five outputs after an ideal step to `1,000,000 µV` at `alpha = 0.2`. Compare
   with a small native test before touching hardware.
2. **Coefficient tradeoff:** predict response and steady spread for alpha 0.1,
   0.5, and 1.0. Add known-response tests first, run equal physical protocols,
   and restore 0.2.
3. **Invalid coefficient:** temporarily set `ALPHA` to 0.0. Predict startup
   fault, valid-row filter disposition, and refused `r`; observe, then restore
   0.2 and rerun strict tests.
4. **Reset scope:** after a steady run send `s`, then `r`, then `s`. Identify
   every field that cleared and every field that deliberately persisted. Show
   that the next accepted value initializes directly.
5. **Invalid calibration gate:** in a temporary branch make the two code points
   equal. Predict that schedule and ADC counts continue while filter accepted
   count does not; restore the record and provenance afterward.
6. **Skipped-slot composition:** add a host-only composition test that services
   a schedule several periods late and calls the filter exactly once for the
   single real value. Assert the miss count and filter accepted count
   independently.
7. **Ordering alternative:** model raw-code filtering followed by calibration
   in a host test. Find where rounding or clamping makes it differ from the
   checked-in calibration-first policy.
8. **Observer load:** suppress nine of every ten CSV rows while retaining every
   acquisition/update and counting suppressed reports. Compare lateness and
   misses; restore full evidence output afterward.

Restore the checked-in constants, calibration provenance, and reporting schema
after each temporary change.

## Completion gate

Before continuing, you can:

- derive both forms of the recurrence and explain first-sample initialization;
- calculate approximate accepted-update counts for 63% and 90% response at
  `alpha = 0.2`;
- distinguish sample-domain response from wall time when slots or inputs are
  missing;
- explain and defend calibration-before-filter ordering and the treatment of
  clamp status;
- show a steady-input comparison of calibrated versus filtered spread with all
  exclusions and provenance recorded;
- show an up/down response run with accepted-update counts, missed slots, and
  lateness;
- demonstrate `r`, explain its narrow reset scope, and show the next direct
  initialization;
- identify every condition that prevents a filter update without fabricating a
  replacement;
- run the strict tests and make one test-first policy experiment; and
- state why reduced variation is not automatically increased accuracy.

Next: [Lesson 13 — PWM is switched time](../13_pwm_is_switched_time/README.md),
which begins the output comparison while retaining the same provenance and
measurement discipline.

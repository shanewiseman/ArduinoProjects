# Lesson 06 — Press-duration events

## Main question

How can a pair of trusted button edges become one higher-level short- or
long-press event without waiting in a blocking loop?

This lesson adds one idea: **event interpretation across time**. The debouncer
from Lesson 04 still decides whether an edge is trustworthy. A new pure
value-in/value-out policy remembers an accepted press timestamp and classifies
the completed pair when the accepted release arrives.

## Hardware and prerequisites

- completed Lessons 03–05
- unchanged [Stage 1 button circuit](../../docs/stage-1-hardware.md)
- no new hardware

The teaching threshold is 1000 ms. It is a declared interaction policy, not a
universal definition of “long.”

## Predict before running

1. Is a duration of exactly 1000 ms short or long?
2. What event appears when the button is held for 3 seconds but not released?
3. Should a button held at the initialization sample acquire an eligible start
   time?
4. What should happen if the interpreter receives `Released` while it is ready?
5. Which two accepted timestamps—not raw electrical edges—define the duration?

## Exact policy

- accepted duration `< 1000 ms` produces `ShortPress`;
- accepted duration `>= 1000 ms` produces `LongPress`;
- classification happens only on `Released`, so crossing the threshold while
  held emits nothing;
- the threshold configuration remains unchanged from an accepted press through
  its release;
- one accepted `Pressed`/`Released` pair produces one gesture;
- a button held at initialization is suppressed until its first accepted
  release, which arms the interpreter without producing a gesture;
- an impossible duplicate or orphan edge latches a visible fault rather than
  guessing which event was lost;
- reset/reinitialization is the only way out of that fault.

Release-time classification deliberately makes short and long mutually
exclusive without adding a “long already reported” substate. The tradeoff is
also explicit: a stuck button or missing release never produces `LongPress`,
and a valid long-press action waits for release.

## Architecture

```text
D2 voltage
   |
digitalRead() + active-low adapter
   |
ButtonState sample + millis()
   |
ButtonDebouncer::update()                 stateful prerequisite
   |
None / Pressed / Released
   |
stepPressDuration(model, event, time)     pure interpretation policy
   |                         |
   |                         `-> gesture, duration, transition/fault reason
   v
next model -> pressRgbIntentFor(state)    pure logical output meaning
   |
active-low RGB adapter + serial diagnostics
```

The interpreter does not read pins, call Arduino time functions, print, mutate
globals, allocate memory, or wait. The `.ino` owns the stored model and replaces
it only with the returned `result.next`.

## State and transition model

| Starting state | Input event | Next state | Result |
|---|---|---|---|
| `Ready` | `None` | same | no gesture |
| `Ready` | `Pressed` | `TimingPress` | save delivery timestamp |
| `Ready` | `Released` | `Fault` | `UnexpectedReleased` |
| `TimingPress` | `None` | same | keep waiting, even past 1000 ms |
| `TimingPress` | `Released` before 1000 ms | `Ready` | one `ShortPress` |
| `TimingPress` | `Released` at/after 1000 ms | `Ready` | one `LongPress` |
| `TimingPress` | `Pressed` | `Fault` | `UnexpectedPressed` |
| `SuppressingBootHold` | `None` | same | no eligible timed start |
| `SuppressingBootHold` | `Released` | `Ready` | arm, no gesture |
| `SuppressingBootHold` | `Pressed` | `Fault` | `UnexpectedPressed` |
| `Fault` | any later representation | same | preserve first fault |
| invalid model state | any | `Fault` | `InvalidState` wins |
| valid non-fault state | invalid event representation | `Fault` | `InvalidEvent` |

Normal output from the tested debouncer alternates `Pressed` and `Released`, so
the unexpected-edge branches are defensive evidence for integration mistakes or
corrupted state. Native tests inject them deliberately.

`press_started_at_ms` is meaningful only while state is `TimingPress`. The
factory initializes that fixed-size field deterministically in every state, but
`Ready`, `SuppressingBootHold`, and `Fault` never use its placeholder as a
gesture start.

## What the duration means

The policy computes unsigned:

```cpp
released_event_at_ms - pressed_event_at_ms
```

Both endpoints are **debounced event-delivery times**. They are not the first raw
contact edges and are not a calibrated measurement of physical hold time.
Debounce and polling can delay the two endpoints by different amounts.

One integration test makes that distinction concrete:

```text
first sampled press candidate:     100 ms
accepted Pressed event:            140 ms
first sampled release candidate:  1105 ms
accepted Released event:          1130 ms

candidate-to-candidate span:      1005 ms
accepted-event duration:           990 ms -> ShortPress
```

The event contract—not intuition about the first contact—decides the result.
A physical action near the threshold can land on either side until the complete
sampling and debounce error is measured.

Unsigned subtraction supports one 32-bit `millis()` rollover. A complete press
must not span a full unobserved wrap. The gesture counters are `uint32_t`
diagnostics and wrap modulo 2^32; no control decision depends on their ordering.

## State ownership and code tour

| State/function | Responsibility and effects |
|---|---|
| debouncer candidate/stable state | owned and mutated only by `ButtonDebouncer` |
| `press_model` | stored by the sketch; policy changes arrive only as returned values |
| `makeInitialPressDurationModel()` | chooses ready, boot suppression, or initial fault explicitly |
| `stepPressDuration()` | validates event sequence, timestamps a press, and classifies one release |
| `pressRgbIntentFor()` | maps policy state to logical RGB intent without knowing polarity |
| `readObservedButtonState()` | owns D2 sampling and the `LOW`-means-pressed conversion |
| RGB adapter functions | request inactive startup levels and mutate the active-low onboard output |
| report functions | format already-decided evidence; they do not alter policy |
| `setup()` | configures resources and gives both policies the same initial sample/time |
| `loop()` | samples once, composes both policies once, commits, then performs effects |

The lesson keeps a byte-identical local copy of `button_debouncer.h` so its
Arduino sketch remains standalone. `make check-lesson-copies` turns accidental
copy drift into a build failure. Stage 3 uses this accumulated duplication as
concrete motivation for the shared library introduced in Lesson 16.

## Output meaning

| Interpreter state | RGB appearance | Meaning |
|---|---|---|
| `Ready` | green | next accepted press can start a gesture |
| `TimingPress` | approximate yellow | a valid press is being timed |
| `SuppressingBootHold` | red | release once to arm after boot |
| `Fault` or invalid | magenta | event-sequence/model fault is latched |

Short versus long is reported over serial; the RGB shows persistent policy
state rather than a one-loop event that would be too brief to see. A timed
result flash would introduce another timer policy, so it is left as an exercise.

## Run native tests first

```sh
make -C "Giga R1/Learning" test-press-duration
```

The tests cover initialization, an end-to-end boot-held recovery, all normal
states, the teaching boundary at 999/1000/1001 ms,
duplicate/orphan/invalid events, state-validation
precedence, latched faults, metadata and counter behavior, zero threshold,
timestamp rollover, every RGB intent, and the debouncer-to-duration trace above.

The direct command remains visible:

```sh
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/06_press_duration_events/press_duration.cpp" \
  "Giga R1/Learning/lessons/06_press_duration_events/host_tests/press_duration_tests.cpp" \
  -I"Giga R1/Learning/lessons/06_press_duration_events" \
  -o /tmp/press_duration_tests
/tmp/press_duration_tests
```

## Build and observe on GIGA

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/06_press_duration_events"
```

After upload, release the button if startup is red. Try a clearly short action
and then hold past one second before releasing:

```text
press=STARTED at_ms=...
gesture=SHORT_PRESS duration_ms=... short_count=1 long_count=0
press=STARTED at_ms=...
gesture=LONG_PRESS duration_ms=... short_count=1 long_count=1
```

Notice that yellow persists after the one-second threshold and classification
still waits for release. Record durations around the boundary rather than
trying to make a physical press exactly 1000 ms.

## Timing and observer boundaries

The “initial” button state is sampled in `setup()` **after** the bounded USB
serial wait, which may last up to two seconds. A button pressed before or during
that wait and still held at the sample is intentionally treated as the
initialization hold and must be released to arm.

Normal-loop serial reporting is the remaining potentially blocking observer.
The sketch applies an already-decided RGB transition before printing, but a slow
or backpressured print can enlarge the next input-sampling gap. That can delay a
later debounced endpoint and therefore change a near-threshold accepted
duration. Lesson 07 measures this service gap rather than assuming it is small.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| button never leaves green | electrical input or debouncer | power off and inspect wiring; then rerun Lessons 03 and 04 |
| yellow never returns to green | stuck/missing release | compare Lesson 04's accepted release event before changing duration policy |
| red immediately after boot | declared boot-held policy | release once; investigate wiring only if red remains |
| long appears only after release | expected policy | reread the release-time tradeoff; it is not scheduler lag |
| borderline presses vary | sample/debounce timing near threshold | use reported accepted duration and avoid claiming physical precision |
| magenta with a fault line | edge-stream/model contract | preserve the transcript and reproduce the named branch in host tests |
| correct gesture text, wrong color | output adapter | compare state name, pure RGB test, and active-low writes in that order |

## Exercises

1. **Threshold:** change the policy to 1500 ms by changing an exact-boundary
   test first, then the shared `TEACHING_LONG_PRESS_THRESHOLD_MS` value in
   `press_duration.h`. The sketch deliberately derives its policy from that
   same value.
2. **Boundary bug:** change `>=` to `>` and identify the one test that exposes
   the 1000 ms semantic change.
3. **Boot policy:** deliberately remove suppression and explain the phantom or
   unknowable duration that results from assigning setup time to a held button.
4. **While-held long:** add a `LongReportedAwaitingRelease` state before emitting
   while held. Tests must prove the release cannot emit a second gesture.
5. **Presentation:** add a nonblocking 250 ms blue/green result flash. Keep its
   timestamp and state outside the gesture classifier and explain why.
6. **Measurement:** log raw candidate and accepted-event endpoints. Quantify the
   difference without calling one trial a worst-case bound.

## Completion gate

Trace D2 voltage through raw sample, debounce, paired-event interpretation, RGB
intent, and active-low output; explain all four states and the exact threshold,
boot, malformed-stream, release-time, and rollover policies; pass the native
tests; demonstrate short and long actions; and make one test-first policy change.

Next: [Lesson 07 — Measured cooperative-loop budget](../07_measured_loop_budget/README.md).

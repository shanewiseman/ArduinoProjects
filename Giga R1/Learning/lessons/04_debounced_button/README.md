# Lesson 04 — Debounced button

## Main question

How can noisy raw samples become one logical `Pressed` or `Released` event per
accepted stable transition without blocking the rest of the firmware?

The answer is a small deterministic, stateful policy object with no Arduino
calls. The same header is compiled once for the GIGA and once as a native
desktop test.

## Hardware and prerequisite

- complete Lesson 03 and retain its [button wiring](../../docs/stage-1-hardware.md)
- no new hardware

Use your Lesson 03 observations to question the 25 ms teaching default. It is a
declared policy, not a universal property of buttons.

## Predict before running

1. Which layer knows that electrical `LOW` means `Pressed`?
2. What three pieces of state are needed to distinguish stable state from a
   possible new state?
3. If input changes at 100 ms and remains unchanged, when can a 25 ms debouncer
   first accept it?
4. What should happen when input returns to the stable state after only 10 ms?
5. Should a button already held during boot emit a synthetic press event?

## Architecture

```text
hardware adapter          stateful, hardware-free policy      output/diagnostics

D2 -> digitalRead() ->           ButtonState ->              ButtonEvent ->
      LOW/HIGH       convert     ButtonDebouncer.update()     LED + serial
                          |              |
                          |         no Arduino API
                          |         no pin polarity
                          |         no allocation
```

The active-low conversion exists only in `readObservedButtonState()`. The
policy class cannot mention `D2`, `LOW`, `HIGH`, pull-ups, LEDs, or serial
ports. Its result is deterministic for a given initial state and sample
sequence, but `update()` mutates the object's private state. Lesson 05 will
contrast this with a pure value-in/value-out transition function.

## State model and invariants

| Private state | Meaning |
|---|---|
| `stable_interval_ms_` | required observed candidate age before acceptance |
| `stable_state_` | last logical state accepted by policy |
| `candidate_state_` | most recently observed state that might replace stable state |
| `candidate_since_ms_` | first sample of the current candidate run |
| `initialized_` | whether explicit boot policy was supplied by `reset()` |

The algorithm on every sample is:

```text
not initialized?                 -> no event
observation differs from candidate? -> replace candidate and restart its clock
candidate equals stable?         -> no pending change, no event
candidate age below interval?    -> still pending, no event
otherwise                        -> accept candidate and emit one edge event
```

After an event, candidate and stable state match. Repeated identical samples
therefore cannot emit duplicate events.

“Run” here means **no contradictory sample was observed**. Polling cannot prove
that the electrical signal stayed unchanged between calls. A short transition
and return between samples is invisible, while a sampled opposite state that
persists for the interval is accepted even if a person would call it unusually
long bounce.

The one-event expectation is therefore conditional: the loop must keep
sampling, and every unintended sampled opposite-state run must be shorter than
the selected interval. The policy guarantees one event per accepted stable
transition, not unconditionally one event per human action. Lesson 03 evidence
is how you choose and then challenge the 25 ms starting policy.

The public methods require `ButtonState` to be one of its declared enum values
and timestamps to advance modulo 2^32 without a complete unobserved wrap. The
Arduino adapter satisfies the enum precondition by constructing only `Pressed`
or `Released`. The debouncer does not silently reinterpret corrupted enum data;
defensive fault containment for richer models begins in Lesson 05.

## Example bounce trace

For a 10 ms stable interval:

| Time | Observation | Policy action | Event |
|---:|---|---|---|
| 5 ms | Pressed | new candidate starts | none |
| 8 ms | Released | candidate returns to stable | none |
| 11 ms | Pressed | fresh candidate starts | none |
| 20 ms | Pressed | candidate age is 9 ms | none |
| 21 ms | Pressed | candidate age is 10 ms; accept | `Pressed` |
| 30 ms | Pressed | already stable | none |

The interval is measured from the **last observed change of candidate**, not
from the first hint that a press might be occurring.

## Code tour

| Function/member | Responsibility and owned effects |
|---|---|
| `readObservedButtonState()` | samples D2 and performs the only active-low input conversion |
| `ButtonDebouncer::reset()` | declares boot state and cancels any pending candidate without emitting an event |
| `ButtonDebouncer::update()` | mutates only debounce state and returns at most one edge event |
| `writeStableButtonStateToLed()` | converts accepted logical state to the active-low green LED |
| `reportAcceptedEvent()` | reports an already-accepted event; it does not decide policy |
| `setup()` | configures ownership, bounds the serial wait, samples boot state, and initializes policy |
| `loop()` | samples time/input once, advances policy once, and reacts only to an emitted event |

## Why this lesson has a header

`button_debouncer.h` is the first code in the track compiled in two environments:

- the `.ino` file adapts real pins and time to the policy;
- `host_tests/debouncer_tests.cpp` drives deterministic timestamp/sample
  sequences without needing a board.

That is a concrete reason to separate files: test the decision logic without
USB, physical timing, or serial output. The implementation remains short and
visible; moving it did not turn it into an unexplained library.

The C++ mechanics support the architecture:

- `enum class` prevents raw integers from masquerading as states/events;
- private fields enforce single-owner state;
- `namespace giga_learning` avoids accidental name collisions;
- `noexcept` documents that operations do not throw;
- fixed-size fields mean no dynamic allocation.

## Run host tests first

From the repository root:

```sh
make -C "Giga R1/Learning" test-debouncer
```

The tests cover clean edges, bounce, a short glitch, no duplicate events,
pending-candidate cancellation by reset, a zero interval, and press/release
timestamp rollover. Read the test sequence as executable examples; no test
framework hides the inputs. `make -C "Giga R1/Learning" test-host` remains the aggregate
gate after you have also studied Lesson 05.

You can also see the underlying command directly:

```sh
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/04_debounced_button/host_tests/debouncer_tests.cpp" \
  -o /tmp/debouncer_tests
/tmp/debouncer_tests
```

## Build and observe on GIGA

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/04_debounced_button"
```

The green onboard channel shows accepted stable state, not raw contact state.
One ordinary press-and-release should produce exactly:

```text
event=PRESSED stable=PRESSED at_ms=...
event=RELEASED stable=RELEASED at_ms=...
```

Raw bounce that appeared in Lesson 03 should no longer produce extra logical
events if the recorded signal satisfies the stated assumption. From the first
observed candidate sample, event latency is at least the stable interval and at
most that interval plus the **maximum** gap between later samples. From the
physical edge, add the delay until the first sample. This sketch does not yet
measure or guarantee a maximum loop-service gap, so treat responsiveness as a
hypothesis to validate; the Stage 1 timing-budget extension will instrument it.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| no startup text and no LED response | tool/upload or USB serial | return to Lesson 00 and confirm board, port, baud, and cable |
| startup text appears but button never changes | electrical/input adapter | power off, compare wiring with the hardware guide, then rerun Lesson 03 |
| many events for one action | signal assumption or debounce policy | capture raw edges and compare longest observed run with 25 ms |
| every event is delayed noticeably | policy interval or loop-service time | timestamp the first raw sample and accepted event; avoid guessing |
| serial says `PRESSED` but LED meaning is reversed | output adapter | inspect only the active-low conversion in `writeStableButtonStateToLed()` |

## Rollover reasoning

The policy computes age as unsigned subtraction:

```cpp
now_ms - candidate_since_ms_
```

That works when the 32-bit counter crosses from `0xFFFFFFFF` to zero. It cannot
detect that one or more complete counter wraps passed without a call. The host
test uses small values around the boundary so rollover behavior is demonstrated
in milliseconds rather than waiting roughly 49.7 days.

## Exercises

1. **Trace:** manually walk the example table using the header before running
   the test.
2. **Policy:** set the hardware interval to 5 ms, then 100 ms. Measure false
   events and perceived latency rather than declaring one value “best.”
3. **Test first:** change the reset-cancellation sequence to reset as `Pressed`;
   predict which later observation can become the next event, then encode it.
4. **Fault injection:** incorrectly refresh `candidate_since_ms_` on every sample
   and explain why a held button is never accepted.
5. **Boundary:** change one `>=`/`<` decision so an event occurs one millisecond
   late, and identify which exact-boundary test catches it.

## Completion gate

Explain every private field and the sampled-signal assumption, trace a bouncing
sequence by hand, run the native tests, demonstrate one press and release on
hardware, and change a test before changing policy code.

Next: [Lesson 05 — Traffic-light state machine](../05_traffic_light_fsm/README.md).

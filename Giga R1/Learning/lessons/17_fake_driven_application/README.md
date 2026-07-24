# Lesson 17 — Fake-driven application

## Main question

How can we test the order and number of hardware effects without pretending
that pure arithmetic tests cover application orchestration?

This lesson introduces **dependency injection at useful substitution
boundaries**. It runs the production `SignalApplication` with a manual clock,
scripted sensor, and recording output. It adds no real sensor or output calls.

## Prerequisites and hardware

Complete Lesson 16 and read the
[Stage 3 architecture guide](../../docs/stage-3-architecture.md).

Use USB only. Disconnect the potentiometer, D3/DAC instruments, and all
external circuits. The deterministic transcript is synthetic evidence, not a
measurement of ADC, timing, PWM, or DAC behavior.

## Predict the exact trace

The configured period is 100 us, the clock starts at 1000 us, the calibration
maps code 0..100 to 0..1000 microvolts, filter alpha is 1.0, and output maxima
are 255 and 4095.

Before uploading, fill in:

| Scenario | Clock read? | Sensor read? | Output method? | Status | Misses |
|---|---:|---:|---|---|---:|
| service before start | | | | | |
| start at 1000 | | | | | |
| service at 1099 | | | | | |
| valid code 25 at 1100 | | | | | |
| ordinary read error at 1200 | | | | | |
| valid code 100 at 1505 | | | | | |
| reset | | | | | |

Also predict the recorded PWM/DAC codes after each row. Distinguish “held
previous” from “called the output again with the previous codes.”

## Architecture

```text
ManualClock ------+
                  |
ScriptedSensor ---+--> production SignalApplication
                  |         |
RecordingOutput <-+         `--> production GigaSignalCore

No Arduino peripheral API appears in any of the three fakes.
```

The constructor receives references rather than constructing dependencies.
This is dependency injection. It gives the test control over time and input,
and it gives the recording output visibility into effects.

## Why these interfaces exist

| Port | Real reason for substitution |
|---|---|
| `ClockPort` | deadlines and rollover can be selected without waiting |
| `SignalSensorPort` | valid, absent, and contradictory observations are deterministic |
| `SignalOutputPort` | tests count and order commands without driving pins |

There is no `CalibrationPort` or `FilterPort`. Those policies are already
direct deterministic functions. Adding interfaces around them would add
indirection without a useful test substitute.

## Lifetime and dispatch

The fake objects are declared before the application and have static lifetime.
The application stores references, so they must outlive it. Copying the
application is disabled.

Port functions are virtual. This is runtime polymorphism:

- a vtable/indirect call has a real size and timing cost;
- no heap allocation is required here;
- production and fake adapters share one narrow contract; and
- the cost can later be measured against a requirement.

“Avoid all virtual functions” and “interface everything” are both weaker rules
than “introduce indirection only for a demonstrated substitution.”

## One-step effect budget

Construction performs no I/O. `start()` commands zero and then reads the
clock once to anchor a valid schedule. One `serviceOnce()` performs:

```text
clock once
  -> if early: return
  -> if due: sensor once
       -> accepted: output apply once
       -> ordinary error: no output call
       -> internal fault: output zero once and latch
```

There is no loop that waits for the fake time to advance and no catch-up burst
when several sample slots were missed.

## Result validity

`SignalServiceResult` uses explicit `has_*` flags because the C++14 baseline
does not provide `std::optional`. For a waiting result:

- time and schedule decision are meaningful;
- sample and pipeline step are placeholders; and
- reading placeholder fields as evidence is a caller bug.

The native suite asserts these relationships.

## Run the deterministic board transcript

Upload the sketch and monitor at 115200 baud. It runs once during `setup()`
and then leaves `loop()` empty.

Expected high-level sequence:

```text
before_start -> NOT_STARTED, no port call
start        -> zero recorded, schedule anchored at 1000
1099         -> WAITING
1100         -> APPLIED
1200         -> INPUT_REJECTED / HELD_PREVIOUS
1505         -> APPLIED with skipped-slot evidence
reset        -> zero recorded, schedule phase retained
```

The final `TOTAL` line must reconcile the individual trace. These values are
software call evidence only.

## Run the native application tests

```sh
make -C "Giga R1/Learning" test-signal-application
```

The suite compiles the production core and application, then supplies fakes. It
covers:

- effect-free construction and exact start order;
- waiting/due call graphs;
- two different output maxima from one intent;
- ordinary read-error hold with no output call;
- late service with only one sensor read;
- configuration failure before a clock read;
- runtime corruption, zero command, and fault latch;
- reset scope; and
- stable diagnostic names.

Tests do not prove virtual-call cost, Arduino adapter correctness, or physical
levels. Lesson 18 adds those evidence layers.

## Failure diagnosis

| Observation | Likely issue |
|---|---|
| trace differs between identical resets | fake owns hidden/non-reset state |
| sensor read occurs at 1099 | schedule/application orchestration |
| output apply occurs after ordinary error | hold policy/application |
| repeated calls after latched fault | application fault gate |
| board transcript passes but host test fails | test/build flags or source mismatch |
| expected A0/D3/DAC activity | category error; no hardware adapter exists |

## Exercises

1. Add an exact-deadline second valid sample to the native test first, then the
   board scenario. Reconcile every call counter.
2. Create a constant sensor fake with no clock/output changes. The application
   source must remain untouched.
3. Add a fake output event log and prove start order is zero then clock, while
   due service is clock then sensor then apply.
4. Predict the trace across 32-bit timestamp rollover, add the host test, and
   only then add it to the board transcript.
5. Explain when templates/static polymorphism might replace virtual ports and
   what measurement would justify that refactor.

## Completion gate

Draw the production application call graph and explain:

- why construction is effect-free;
- why each port has a useful substitute;
- exact adapter lifetime requirements;
- the maximum calls made by one service step;
- why a hold causes no output method call; and
- what the deterministic test still cannot prove physically.

Then add one fake-driven scenario test before changing production behavior.

Next: [Lesson 18 — Layered signal firmware](../18_layered_signal_firmware/README.md).

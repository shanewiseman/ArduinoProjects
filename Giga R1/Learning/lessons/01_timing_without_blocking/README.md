# Lesson 01 — Timing without blocking

## Main question

How can firmware wait for time to pass while remaining available for other
work?

Lesson 00 encoded the phase in the program counter and stopped inside
`delay()`. This lesson stores the phase and start time explicitly, lets `loop()`
run continuously, and gives two small tasks a chance to progress.

## Prerequisite and hardware

- completed Lesson 00
- GIGA R1 WiFi and USB-C cable only

## Predict before running

1. Roughly how many times do you think `loop()` can run each second?
2. Will serial printing increase or decrease that number?
3. Why does `nowMs - phaseStartedAtMs` remain valid when `millis()` wraps?
4. If execution pauses for 5 seconds, should the LED replay missed phases or
   start one full phase when work resumes?

Question 4 has no universal answer. The code chooses and documents one policy.

## Architecture

```text
                         loop() repeats
                               |
                   read current time once
                         /             \
                        v               v
              updateColorTask     updateReportTask
                 |      |              |      |
              elapsed? state         elapsed? count
                 |      |              |      |
                 `-> RGB pins          `-> USB serial
```

The tasks are cooperative: neither preempts the other, so each must return
quickly. They share a clock reading but own separate timing state.

| State | Owner | Meaning |
|---|---|---|
| `currentColor` | color task | color identity, retained during its following dark gap |
| `colorIsOn` | color task | whether the current phase is illuminated or dark |
| `phaseStartedAtMs` | color task | timestamp used to decide when that promise ends |
| `lastReportAtMs` | report task | start of the reporting interval |
| `loopPassesSinceReport` | loop/report task | responsiveness indicator, not a CPU benchmark |

## The elapsed-time pattern

```cpp
const unsigned long elapsedMs = nowMs - startedAtMs;
if (elapsedMs >= intervalMs) {
  // the interval has elapsed
}
```

Use unsigned subtraction, not `nowMs >= startedAtMs + intervalMs`. On this
target, the 32-bit `millis()` count wraps modulo 2^32 (about every 49.7 days).
Unsigned subtraction still produces the correct elapsed value across a wrap.
It cannot reveal that one or more *complete* wraps passed without observation,
so periodic work must be checked at least once per full wrap and its interval
must fit in the counter's range.

## Why this is more responsive

Each task checks whether it is due and returns. The CPU does not sit in a
half-second delay, so another task can react between LED changes. The loop-pass
report makes that available execution visible.

This does **not** mean every underlying operation is guaranteed nonblocking.
USB serial writes can eventually wait for buffer/host progress. Here they are
small and infrequent; later lessons measure and bound I/O behavior explicitly.

## Code tour

- `Color` makes the allowed color identities explicit; `colorIsOn` represents
  the on/dark part of the phase.
- `configureRgbLedPins()` establishes a known dark output before startup waits;
  the color task applies its first red phase only when scheduling begins.
- `applyColorStateToHardware()` is the only function translating state into
  active-low pin writes.
- `updateColorTask()` owns phase transitions and the “resume from now” policy.
- `updateReportTask()` demonstrates independent periodic work.
- `loop()` reads `millis()` once, then offers each task a turn.

The two variables form six possible combinations: three illuminated colors and
the dark gap after each color. Keeping the color identity during darkness makes
the next transition auditable without hidden history. A later finite-state-
machine lesson compares this compound state with six explicit enum values and a
transition table.

## Build and observe

```sh
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/01_timing_without_blocking"
```

Upload and monitor at 115200 baud. The RGB sequence should match Lesson 00, but
you will also see phase changes and a per-second loop-pass count. The exact
count is not portable or stable; its purpose is to show that useful execution
opportunities exist between deadlines.

## Exercises

1. **Guided:** add a separate heartbeat report every 5 seconds without changing
   either existing task's interval.
2. **Timing:** print `elapsedMs` on every phase transition. Compare observed and
   requested durations; explain overshoot in terms of cooperative scheduling.
3. **Fault injection:** add `delay(300)` to `updateReportTask()`. Observe the LED
   timing and loop count. Which task violated the cooperative contract?
4. **Policy:** change `phaseStartedAtMs = nowMs` to
   `phaseStartedAtMs += phaseDurationMs(previousPhase)` with the necessary saved
   value. Compare drift correction with catch-up bursts.
5. **Modeling:** replace `currentColor` plus `colorIsOn` with six states such as
   `RedOn` and `DarkAfterRed`. Which representation makes transitions easier to
   audit, and which makes output mapping simpler?

## Completion gate

Explain cooperative scheduling, identify every state owner, defend the chosen
missed-deadline policy, and add one independent timed behavior without
introducing `delay()` into normal operation.

Next: [Lesson 02 — Serial command console](../02_serial_command_console/README.md).

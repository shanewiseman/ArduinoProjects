# Lesson 10 — Periodic analog sampling

## Main question

What does a requested sampling period mean when a cooperative loop can reach a
deadline late?

Lessons 08 and 09 establish a trusted ADC-code boundary and finite batches.
This lesson adds one primary concern: **time ownership for a continuing sample
stream**. It does not add interrupts, DMA, a queue, or a catch-up burst.

## Hardware and prerequisites

- complete Lessons 08 and 09;
- keep the potentiometer circuit from the
  [Stage 2 hardware guide](../../docs/stage-2-hardware.md);
- keep the input between GND and 3.3 V; and
- complete the Stage 0/1 physical checkpoint before treating measurements as
  course evidence.

The sketch reads A0 at a requested 20,000 us period (50 samples/s) and presents
12-bit codes. Those are requested software settings, not accuracy or
throughput claims.

## Predict before running

1. If the loop first runs 45,000 us after a deadline, should it perform two
   back-to-back ADC conversions to make the row count look correct?
2. If a sample starts exactly on its newest scheduled slot, can it still report
   older missed slots?
3. Which later sample exposes time spent formatting and transmitting the
   current CSV row?
4. What is the difference between scheduled time, service-start time, and
   conversion/service duration?
5. Can a finite zero-miss run prove that the firmware will never miss a slot?

Record the predictions before uploading.

## Timing architecture

```text
low 32 bits of micros()
          |
          v
pure anchored schedule policy
          |
          +-- early ------------------------> no acquisition
          |
          `-- due/late
                |
                +-- count older due slots as missed
                +-- select newest due slot
                +-- request exactly one real acquisition
                v
          A0 analogRead adapter
                |
          signed-result validator
                |
          fixed-schema CSV report
                |
          serial/report cost appears before a later service point
```

The schedule owns planned times. The ADC adapter owns A0. The validator owns
the signed-to-trusted-code boundary. Serial owns presentation only; it does not
change schedule state.

## The skip policy

`makeSampleSchedule(now, period)` places the first deadline one period in the
future. `serviceSampleSchedule(model, now)` returns a complete next model and a
decision.

When service is late, it does this:

```text
oldest due slot       another slot        newest due slot       now
      |                    |                     |                |
      +------ missed ------+------ missed ------+---- lateness ---+
                                                   one real sample
```

The decision attaches one acquisition to the newest slot that is not later
than `now`. Every older due slot is counted as missed. The next deadline stays
on the original phase.

This avoids two dishonest alternatives:

- duplicating one measurement under timestamps at which no measurement
  occurred; and
- taking a burst of conversions and pretending they have the spacing of the
  missed slots.

The policy is not universally correct. A control loop, audio stream, and slow
environmental logger may choose different overload behavior. Here it is named,
tested, and visible.

## Exact timing fields

The sketch emits this header:

```text
SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,lateness_us,missed_slots,total_missed_slots,raw_code,adc_status
```

| Field | Meaning |
|---|---|
| `sequence` | modulo-2^32 count of real acquisition attempts |
| `scheduled_us` | newest planned slot selected for this acquisition |
| `service_start_us` | software timestamp captured immediately before schedule service and ADC work |
| `service_duration_us` | unsigned time from service start through conversion and validation, before CSV printing |
| `lateness_us` | service start minus the selected newest scheduled slot |
| `missed_slots` | older due slots skipped by this decision |
| `total_missed_slots` | modulo-2^32 diagnostic total |
| `raw_code` | trusted code, or `NA` when validation rejected the signed API result |
| `adc_status` | `VALID`, `INVALID_RESOLUTION`, `READ_ERROR`, or `OUT_OF_RANGE` |

`service_start_us` is a software boundary, not the ADC's physical sample-and-
hold aperture. `service_duration_us` includes small scheduling/validation costs
and the synchronous `analogRead()` call; it excludes formatting and printing.

## Schedule model and invariants

| Field | Owner and rule |
|---|---|
| `state` / `fault` | schedule policy; valid pairs are `Waiting`/`None` or `Fault`/a real named fault; first fault latches |
| `period_us` | immutable requested period after construction |
| `next_due_us` | next anchored deadline modulo 2^32 |
| `sample_count` | increments once per real acquisition decision |
| `total_missed_slot_count` | adds skipped slots, never fabricated samples |

A zero period and a period outside the unsigned half range fault at
construction. Corrupt state, fault, state/fault pairing, or period fields
fault during service. An incoherent model normalizes to a coherent
`Fault`/`InvalidState` pair, and a coherent fault retains its first real
reason. A faulted model never requests another acquisition.

The rollover comparison is valid under this explicit precondition: the loop
must inspect the schedule often enough that the intended relationship between
`now` and `next_due_us` never becomes ambiguous by half the 32-bit microsecond
range (about 35.8 minutes). The 20 ms teaching period is far smaller, but a
halted board can violate the precondition. Restarting creates a new schedule.

## Adapter and core boundaries

The checked-in sketch explicitly calls:

```cpp
analogReadResolution(12);
```

In ArduinoCore-mbed 4.6.0 this global setting changes how the normalized
16-bit Mbed return is shifted for Arduino presentation. It does not prove 12
accurate or noise-free bits. `analogRead(A0)` still returns signed `int`, so the
Lesson 08 validator runs before any unsigned conversion.

Setup performs one labeled warm-up conversion before constructing the
schedule. In the pinned core, first use lazily creates the Mbed `AnalogIn`
wrapper. Keeping that one-time allocation outside the measured stream removes
it from steady-state service durations; it does not claim that the core is
allocation-free.

## Serial and observer effects

Acquisition happens before its CSV row is formatted. Printing can still block
or take variable time when the host is slow, disconnected, or backpressured.
That time appears as later lateness or missed slots.

The command adapter processes at most one byte per loop pass after due sample
work:

| Command | Effect |
|---|---|
| `s` | print current schedule/ADC/reject counters |
| `x` | run the named stall only when its compile-time duration is nonzero |
| `?` | print help |
| CR/LF | ignore |
| anything else | reject and count without changing the schedule |

`INJECTED_STALL_MS` is `0` in the checked-in build. Temporarily changing it to
`50` and sending `x` should make skipped slots observable. Restore it to zero
afterward; the stall is not part of normal behavior.

## Run the native policy tests

From the repository root:

```sh
make -C "Giga R1/Learning" test-sample-schedule
```

The tests cover invalid and maximum periods, early and exact service,
sequential phase and cumulative counts, one- and multi-period lateness, the
newest-slot policy, timestamp rollover (including multi-slot lateness across
wrap), diagnostic-counter wrap, corrupt enums/pairings, and fault latching.

## Build and run

Compile every implemented lesson with:

```sh
make -C "Giga R1/Learning" compile
```

Upload `10_periodic_analog_sampling.ino`, open the monitor at 115200 baud, and
record at least 30 seconds without touching the potentiometer. Then move it
slowly and repeat. Do not edit or hide missed rows.

A schematic example, not measured evidence:

```text
CONFIG adc_bits=12 period_us=20000 injected_stall_ms=0
SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,lateness_us,missed_slots,total_missed_slots,raw_code,adc_status
SAMPLE,1,125000,125003,41,3,0,0,2047,VALID
```

Your values will differ. A zero-miss run is evidence only for that board,
build, host connection, duration, and workload.

## Code tour

| Component | Responsibility |
|---|---|
| `makeSampleSchedule()` | validate the period and create the first deadline |
| `serviceSampleSchedule()` | decide early/due, skip policy, timing evidence, and next model |
| `readValidatedSample()` | call the A0 adapter and preserve signed failures |
| `printSampleRow()` | format a completed immutable observation |
| `serviceOneCommand()` | bound command parsing to one byte per pass |
| `loop()` | capture the boundary, compose one decision, acquire at most once, then diagnose |

The schedule module contains no Arduino headers. Its host tests execute the
same production policy used by the sketch.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| no startup text | upload/USB/baud | return to Lesson 00 and verify 115200 baud |
| only `READ_ERROR` | pin/API adapter | confirm the sketch uses the `A0` symbol, not a numeric digital pin |
| plausible but motionless codes | circuit | power off and inspect wiper-through-1 kΩ-to-A0 wiring |
| frequent misses only while printing | observer/transport | preserve the run, reduce output rate as an exercise, and compare |
| `SCHEDULE_FAULT` | model/configuration | inspect the named fault before changing timestamps |
| large lateness after `x` | expected injection evidence | restore the constant to zero and rebuild |
| no misses in one run | finite evidence | record the workload and duration; do not promote it to a guarantee |

An open analog input can return an in-range, changing code. Range validation
cannot diagnose a disconnected wire.

## Exercises

1. **Rates:** predict and compare 100,000 us (10/s), 20,000 us (50/s), and
   5,000 us (200/s). Record output load and misses with each result.
2. **Fault injection:** set the named stall to 50 ms, send `x` once, explain the
   selected newest slot and missed count, then restore zero.
3. **Observer:** print only every tenth sample while still acquiring every
   slot. Add a report-suppression counter so missing rows are not confused with
   missing acquisitions.
4. **Wrong policy:** in a test-only branch, return one decision per missed slot.
   Explain why rapid conversions cannot reconstruct earlier physical values.
5. **Boundary:** change the period to zero and identify the native test and
   runtime fault that reject it.
6. **Timing scope:** move the service-start timestamp to immediately before
   `analogRead()`. Explain exactly which work leaves the duration and lateness
   definitions.

Restore the checked-in constants and rerun tests after each exercise.

## Completion gate

Before continuing, you can:

- draw and explain the schedule state and newest-due-slot policy;
- distinguish requested period, scheduled time, actual service start,
  duration, lateness, and skipped slots;
- show a timed CSV run and compute actual start-to-start gaps from it;
- report maximum observed lateness, duration, and total missed slots with the
  run duration and workload;
- demonstrate the named stall, then show a restored rerun;
- explain the half-range/rollover precondition and signed ADC failure boundary;
- make and restore one test-first schedule-policy change; and
- state why finite maxima and zero misses are not hard real-time guarantees.

Next: [Lesson 11 — Two-point calibration](../11_two_point_calibration/README.md).

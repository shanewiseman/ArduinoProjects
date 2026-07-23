# Stage 3 architecture guide

Stage 3 changes the structure of the calibrated signal firmware without
inventing new signal-processing behavior. Lessons 08–15 first made every
policy visible in local files. Lessons 16–18 now ask how the same understood
behavior can be reused and tested without letting a library become a black box.

## Dependency rule

Dependencies point inward toward code with fewer external assumptions:

```text
Lesson 18 composition root (.ino)
+-- Arduino clock/sensor/output adapters ---> Arduino API and GIGA pins
+-- presentation/commands ------------------> USB Serial
`-- SignalApplication ---------------------> port contracts
                      |
                      `--------------------> GigaSignalCore
                                               (no Arduino calls)
```

`GigaSignalCore` does not include `Arduino.h`, know pin numbers, print text,
or own time. `GigaSignalApplication` knows only three effects: read a
microsecond clock, read one validated sample, and issue an output command. The
`.ino` is the **composition root**: the one place that constructs real
objects and connects those dependencies.

A physical adapter may depend on application contracts. The application must
not reach outward to `analogRead()`, `analogWrite()`, `micros()`, or
`Serial`.

## Concrete vocabulary

| Term | Meaning here | File evidence |
|---|---|---|
| core policy | state/calculation needing no device | `GigaSignalCore/src` |
| application policy | order core work and effects | `signal_application.cpp` |
| port | smallest interface needed from outside | `signal_ports.h` |
| adapter | real or fake implementation of a port | Lessons 17 and 18 |
| dependency injection | pass adapter references into the application | constructor |
| composition root | create and connect every real object visibly | Lesson 18 |

An interface is not automatically good architecture. These three exist because
each has two useful implementations: deterministic fake and GIGA adapter. No
interface wraps calibration or filtering because direct pure calls are already
substitutable in tests.

## Extraction evidence

The six Stage 2 policies were copied into `GigaSignalCore` byte-for-byte:
signed ADC validation, anchored scheduling, calibration, one-pole filtering,
normalized output mapping, and the composed signal pipeline.

The `check-stage3-core-extraction` gate compares all public/source files with
Lesson 15. Extraction therefore changes the build boundary, not algorithms.
Lesson 15 remains a self-contained checkpoint; Stage 3 uses the library as its
single source of truth.

## Runtime and ownership cost

`SignalApplication` stores references to its clock, sensor, and output. Those
adapters must be constructed first and outlive it. Copy construction and copy
assignment are deleted so reference ownership cannot be accidentally copied.

Port calls use virtual dispatch. This normally adds a vtable pointer per
adapter and an indirect call at a boundary. It does **not** require heap
allocation here: every long-lived object is statically owned. That cost buys a
specific substitution—the production application runs unchanged against host
fakes. Lesson 18 exposes service duration so the boundary can be measured.

One `serviceOnce()` call is bounded to:

```text
one clock read
  + zero or one sensor read
  + zero or one output-port call
  + no deadline-waiting loop
  + no allocation owned by either course library
```

Serial presentation remains outside this bound.

## C++14 result validity

C++14 has no `std::optional`. A service result therefore carries
`has_time`, `has_schedule_decision`, `has_sample`, and
`has_pipeline_step`. Fields guarded by a false flag are placeholders and
must not be interpreted. Lesson 17 tests this explicitly.

## Failure boundary

| Condition | Result | Adapter effect |
|---|---|---|
| not started | `NOT_STARTED` | none |
| deadline not due | `WAITING` | clock only |
| accepted sample | `APPLIED` | apply two codes |
| ordinary ADC error | `INPUT_REJECTED` | no output call; hold |
| corrupt/config/internal state | `FAULTED` | command zero once; latch |

“Commanded zero” describes an issued request. Arduino's sequential
`analogWrite()` calls provide no acknowledgement, are not atomic, and do not
prove physical voltage. This remains an unloaded teaching circuit, not a
general actuator safety architecture.

## Hardware and evidence

- Lesson 16 uses only the protected A0 potentiometer. D3 and DAC0 are not
  touched; their codes are printed intent.
- Lesson 17 uses USB Serial only. All time, samples, and outputs are synthetic
  and labeled.
- Lesson 18 reuses the [Stage 2 hardware guide](stage-2-hardware.md): protected
  A0 plus separate D3 PWM and DAC0/A12 measurement nodes.

Never connect D3 to DAC0/A12 or either output to A0.

Evidence sequence:

1. Run core parity and host tests before changing an algorithm.
2. Predict Lesson 17's exact trace and call counts.
3. Capture Lesson 18 normal, ordinary-error, reset, and latched-fault traces.
4. Measure D3 and DAC0 separately with instrument context.
5. Replace only the sensor adapter and show application/core sources unchanged.

See [ADR 0001](decisions/0001-stage-3-dependency-direction.md) for the decision,
alternatives, and accepted costs.

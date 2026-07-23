# Lesson 16 — Reusable signal core

## Main question

When does moving understood code into a library improve maintainability, and
how can we prove that extraction did not secretly change behavior?

This lesson introduces one concern: **a reusable build/dependency boundary**.
It does not add a new algorithm. The ADC, calibration, filter, mapping, and
pipeline policies are the Lesson 15 implementations.

## Prerequisites and hardware

Complete Lesson 15's code tour and host tests. Read the
[Stage 3 architecture guide](../../docs/stage-3-architecture.md).

Use only the protected potentiometer input from the
[Stage 2 hardware guide](../../docs/stage-2-hardware.md):

1. power disconnected while wiring;
2. 10 kOhm potentiometer between 3V3 and GND;
3. wiper through 1 kOhm to A0; and
4. AREF left unconnected.

Lesson 16 does not configure or write D3 or DAC0/A12. Printed PWM/DAC codes are
software intent, not electrical output.

## Predict before running

Write answers first:

1. Does an `#include` copy a library's implementation into the sketch source?
2. Which files must be compiled and linked to satisfy
   `processSignalSample()`?
3. Should extraction change the result for the same model and input?
4. Does a printed DAC code imply DAC0 was configured?
5. Which dependency would make this library impossible to test without an
   Arduino core?
6. Why preserve Lesson 15 instead of editing it to consume the new library?

## Before-and-after architecture

```text
Lesson 15
  .ino
   + local adc/calibration/filter/mapping/pipeline .h/.cpp copies

Lesson 16
  .ino -------------------------> GigaSignalCore public headers
   A0 + Serial adapters                 |
                                       `-> production .cpp files
```

The sketch includes one umbrella, `<GigaSignalCore.h>`. That header declares
the public pieces; the corresponding `.cpp` files supply definitions at link
time. The Arduino library manifest tells the build system where those sources
live. The umbrella is convenience, not a mechanism that hides the individual
component headers.

## What was extracted

`GigaSignalCore/src` contains:

| Component | Hardware dependency |
|---|---|
| `adc_sample.*` | none; accepts an already returned signed integer |
| `sample_schedule.*` | none; accepts an explicit timestamp |
| `linear_calibration.*` | none |
| `one_pole_filter.*` | none |
| `output_mapping.*` | none |
| `signal_pipeline.*` | none; composes the other policies |

There is no `Arduino.h`, pin, `Serial`, `micros()`, `analogRead()`, or
`analogWrite()` in the core. The Lesson 16 `readA0()` adapter calls
`analogRead()` and immediately passes its signed result to the shared
validator.

The Makefile compares every extracted policy file byte-for-byte with Lesson
15. This is stronger evidence for an extraction-only change than merely
compiling both versions.

## Ownership and effects

| Resource/state | Owner | Effect boundary |
|---|---|---|
| A0 and `analogRead()` | `readA0()` adapter | only after command `s` |
| ADC resolution | `setup()` | one process-global configuration |
| pipeline/filter history | global `pipeline` model | changed only by `sampleOnce()` or reset |
| serial parser/presentation | sketch | one input byte per `loop()` |
| PWM/DAC intent codes | pure pipeline step | printed only; no pin owner exists |
| extracted source | `GigaSignalCore` | no hardware or presentation effects |

Long-lived objects use static storage. Neither course library allocates memory.
The only wait is the bounded USB Serial startup wait.

## Commands and evidence

Open the Serial Monitor at 115200 baud:

| Command | Behavior |
|---|---|
| `s` | one A0 conversion and one shared pipeline transaction |
| `p` | state/counter report without sampling |
| `r` | reset valid pipeline/filter history |
| `?` | help |
| CR/LF | ignored |
| other byte | rejected and counted |

The CSV header is:

```text
STEP,attempt,raw_api_result,adc_status,pipeline_status,pipeline_fault,calibrated_uv,filtered_uv,permille,pwm_intent_code,dac_intent_code,output_action
```

Send `s` at low, middle, and high potentiometer positions. Confirm that:

- one command increments attempts once;
- filtered output has history after the first accepted sample;
- `p` changes no pipeline counter;
- `r` clears valid dynamic history; and
- no voltage or waveform appears at D3/DAC0 as a result of printed intent.

The checked-in calibration is labeled `NOMINAL_PLACEHOLDER`; it is not
physical calibration evidence.

## Host and build evidence

From the course directory:

```sh
make test-reusable-core
```

The target first rejects extraction drift, then compiles the Lesson 15
production pipeline tests against the library sources instead of lesson-local
sources. The same assertions therefore test the new build boundary.

## Diagnose by layer

| Observation | Likely boundary |
|---|---|
| library not found | Makefile/IDE custom-library path |
| declaration found but undefined reference | source/link boundary |
| core parity check fails | extraction drifted from Lesson 15 |
| raw A0 value invalid | wiring, pin, ADC adapter, or resolution |
| valid raw value but wrong policy result | shared core/configuration |
| D3/DAC waveform expected | expectation error; this sketch has no output adapter |

Do not “fix” a link failure by pasting all implementation into the `.ino`.
Locate whether discovery, declaration, compilation, or linking failed.

## Exercises

1. Replace the umbrella include with only the narrow headers this sketch uses.
   Predict which transitive dependency still makes that set larger than one.
2. Add a pure function that formats no text and reports whether a pipeline
   model is ready. Test it natively before calling it from the sketch.
3. Change `FILTER_ALPHA`, predict the first three step values, then record
   them. This is a configuration experiment, not an extraction change.
4. Use the map/source output from the build to find one core symbol and explain
   why its definition is linked once.

## Completion gate

Explain, without the diagram:

- header declaration versus source definition versus linked program;
- why core code points inward and has no Arduino dependency;
- how parity plus existing behavior tests constrain the refactor;
- which state remains sketch-owned; and
- why an intent code is not a hardware effect.

Then make one small test-first core change or narrow the sketch's includes
without copying library implementation back into the lesson.

Next: [Lesson 17 — Fake-driven application](../17_fake_driven_application/README.md).

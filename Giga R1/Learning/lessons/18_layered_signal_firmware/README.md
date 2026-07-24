# Lesson 18 — Layered signal firmware

## Main question

How do we bind a host-tested application to GIGA hardware while keeping every
physical effect, lifetime, and failure boundary visible?

This lesson adds the **hardware composition root**. It does not change the core
signal algorithms or application sequencing from Lessons 16–17.

## Prerequisites and hardware

Complete Lessons 08–17 and read:

- [Stage 2 hardware guide](../../docs/stage-2-hardware.md); and
- [Stage 3 architecture guide](../../docs/stage-3-architecture.md).

With power disconnected:

1. connect a 10 kOhm potentiometer from 3V3 to GND;
2. connect its wiper through 1 kOhm to A0;
3. reserve D3 as the PWM measurement node;
4. reserve DAC0/A12 as the DAC measurement node; and
5. connect instrument grounds to GIGA GND.

Keep D3 and DAC0/A12 separate. Never connect either driven output to A0 or to
the other output. Keep DAC0 unloaded except for a suitable meter/scope input.
The I/O domain is 3.3 V; leave AREF unconnected.

## Predict before running

1. Which source file contains every `analogRead()`, `analogWrite()`,
   `micros()`, and `Serial` call?
2. What hardware calls happen before `SignalApplication::start()`?
3. Does the application's initial zero command prove either output measured
   0.000 V?
4. If the ADC adapter returns `READ_ERROR`, which output method is called?
5. If it returns the contradictory pair `VALID/-1`, why is that different?
6. Can the two output writes be atomic through this Arduino API?
7. Which source should change to replace A0 with an I2C sensor?

## Composition-root architecture

```text
18_layered_signal_firmware.ino
  |
  +-- ArduinoMicrosClock -------- micros()
  +-- A0SensorAdapter ----------- analogRead(A0) + signed validation
  +-- DualAnalogOutputAdapter --- analogWrite(D3), analogWrite(DAC0)
  +-- Serial commands/reporting
  |
  `-- SignalApplication
          |
          `-- GigaSignalCore
```

The global declarations visibly establish lifetime order:

```text
clock, sensor, output -> application references them
```

They are statically owned. The application libraries use no `new`, `delete`,
`String`, task, interrupt, or hidden polling loop.

## Ownership table

| Resource/state | Sole owner | Contract |
|---|---|---|
| low 32 bits of `micros()` | `ArduinoMicrosClock` | one read per service |
| A0 and ADC call | `A0SensorAdapter` | zero/one read when due |
| ADC resolution and warm-up | sensor `begin()` | configured once |
| D3, DAC0/A12, write resolution | `DualAnalogOutputAdapter` | sequential command calls |
| schedule/pipeline/application state | `SignalApplication` | no Arduino calls |
| calibration/filter/mapping | `GigaSignalCore` | pure state/calculation |
| commands/CSV selection | sketch | presentation does not own sampling |

`analogReadResolution()` and `analogWriteResolution()` are process-global
core settings, so the adapters configure them once rather than on every call.

## Startup sequence

1. Output adapter establishes D3 as LOW GPIO, configures write resolution, and
   commands both output codes zero before the bounded USB wait.
2. Sensor adapter configures ADC resolution and performs one labeled warm-up.
3. USB Serial gets a bounded startup opportunity.
4. Application `start()` independently commands both output codes zero as its
   first visible policy effect.
5. If configuration is valid, it reads the clock and anchors the first
   deadline one period later.

Construction itself performs none of those effects.

Each pair of zero writes is sequential, returns no acknowledgement, cannot be
rolled back, and is not proof of physical safety. Adapter initialization and
application start deliberately each establish their own boundary. Application
diagnostics count application-issued commands, not the adapter's internal
initialization write. “Zero” is the fallback for this unloaded lab only.

## Runtime sequence and timing

`loop()` services at most one serial byte, then calls
`application.serviceOnce()`. The application:

1. reads time once;
2. services the anchored schedule;
3. reads A0 at most once if due;
4. executes one core pipeline transaction; and
5. either applies, holds, or commands zero.

`orchestration_duration_us` measures the application call and real adapter
effects. CSV formatting occurs afterward and can make a future service late.
Use verbose/reduced reporting to observe that effect; neither mode changes
sampling policy.

## Commands

| Command | Behavior |
|---|---|
| `v` | print every accepted sample |
| `q` | print every tenth accepted sample |
| `s` | state, fault, call, sample, and miss counters |
| `r` | reset valid pipeline/filter history and command zero; retain schedule |
| `e` | next sensor call returns ordinary `READ_ERROR` |
| `f` | next sensor call returns contradictory `VALID/-1` and faults |
| `?` | help |
| other byte | reject and count |

`e` is an expected sensor dropout: the filter does not advance and the
output adapter is not called. `f` simulates corruption after the validation
boundary: the application commands zero once, latches, and requires restart.
`r` must refuse to erase that internal fault.

## CSV evidence

```text
APP,sequence,scheduled_us,observed_us,orchestration_duration_us,lateness_us,missed_slots,raw_api_result,adc_status,calibrated_uv,filtered_uv,permille,pwm_code,dac_code,service_status,app_fault,pipeline_fault,output_effect,calibration_provenance
```

Important distinctions:

- `observed_us` is the injected clock value used by the application;
- duration does not include row formatting;
- intent/code fields are not measured voltage;
- an ordinary rejected row retains previous intent codes and says
  `HELD_PREVIOUS`, even though no output call occurred;
- application and pipeline faults remain separate; and
- checked-in calibration is `NOMINAL_PLACEHOLDER`.

Copy measured Lesson 11 calibration values and change provenance only after
retaining the original fit and held-out evidence.

## Verification

```sh
make -C "Giga R1/Learning" test-signal-application
make -C "Giga R1/Learning" compile
```

Native tests prove orchestration against fakes. Board compilation proves the
adapters satisfy the same C++ contracts. Neither proves pin waveforms or
voltage; capture those separately.

## Physical evidence sequence

1. Start with D3/DAC0 disconnected from each other and observe the startup
   transcript.
2. Run `v` at low, middle, and high A0 input; record ADC and both physical
   outputs with instrument/setup uncertainty.
3. Send `e`; confirm one `INPUT_REJECTED,HELD_PREVIOUS` row and no filter
   advance.
4. Send `r`; confirm zero command, cleared pipeline history, and unchanged
   schedule phase/count.
5. Compare equal-duration `v` and `q` windows using status counters.
6. Last, send `f`; confirm one zero command, latched application/pipeline
   reasons, no further ADC reads, and reset refusal.
7. Restart before further normal experiments.

Use a scope to distinguish D3 switched time from DAC0 analog level. Identical
codes still do not imply identical waveforms.

## Diagnose by boundary

| Observation | Inspect |
|---|---|
| library not found | custom-library discovery / Makefile `--libraries` |
| native fake test fails | application/core policy, not pins |
| board compile fails on override/type | adapter-port contract |
| raw value invalid | A0 wiring, ADC adapter, resolution |
| correct codes but wrong node | pin ownership/wiring |
| both outputs appear tied | power off immediately; verify they are separate |
| repeated zero writes after fault | application latch or an external writer |
| sampling stops but outputs remain nonzero after `f` | output adapter/physical evidence, treat as failure |

## Exercises

1. Add a `ConstantSensorAdapter` selected at the composition root. Do not edit
   either library. Predict and test output codes first.
2. Move one Serial call into the application, observe the new native build
   dependency, then revert it and explain why presentation belongs outside.
3. Measure service duration with virtual adapters. Only if a declared budget is
   violated, prototype a static-polymorphism alternative and compare binary
   size and timing with equivalent tests.
4. Add a freshness timeout policy test-first. State whether it belongs in core
   signal policy or application orchestration and defend the dependency.
5. Replace A0 with a future bus-sensor adapter. The application/core sources
   must remain unchanged; the new adapter must document blocking time and
   missing-device behavior.

## Completion gate

Demonstrate:

- passing core parity and fake-driven tests;
- a GIGA build and physical normal/error/fault transcript;
- separate PWM/DAC measurements with instrument context;
- no Arduino calls in either reusable library;
- a dependency diagram and lifetime explanation; and
- one sensor-adapter substitution that does not modify control policy.

You should be able to locate a failure as core calculation, application
sequencing, adapter, electrical wiring, or observation—not merely say “the
library failed.”

This is the final implemented lesson. If the course is extended later,
[proposed Stage 4](../../docs/future-stages-4-11-scope.md) begins with explicit
byte framing before any UART/I2C/SPI sensor driver is allowed to block or hide
malformed input.

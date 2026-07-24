# Lesson 13 — PWM is switched time

## Main question

Why does `analogWrite()` on PWM-capable D3 produce **switched time** rather
than a continuously variable analog voltage?

This lesson gives an Arduino convenience function an explicit contract, traces
it into the pinned core, and then asks the instrument—not the function name—to
identify the physical waveform. Its one new primary concern is the distinction
between a timer-controlled digital waveform and a true analog output.

## Hardware and prerequisites

- completed Lessons 00–12
- Arduino GIGA R1 WiFi and USB-C data cable
- oscilloscope or logic analyzer strongly recommended
- optional LED and series resistor for a brightness observation
- DMM optional, but insufficient as the only waveform instrument

Use the D3 PWM, optional LED/resistor, and instrument-ground wiring in the
[Stage 2 hardware guide](../../docs/stage-2-hardware.md). Power the
board down before rewiring. Measure D3 relative to board GND, use only a safe
instrument ground arrangement, and never drive D3 above the board's permitted
logic voltage.

For a logic analyzer, verify that its input accepts 3.3 V logic, connect its
ground to GIGA GND, and connect only a high-impedance input channel to D3. Do
not connect an analyzer VCC, clock-output, pattern-generator, or other driven
pin to the GIGA.

### Ownership

The sketch is the only owner of:

- D3 and its timer-backed output function;
- the process-global Arduino write-resolution setting;
- the pure output-controller model containing last request, applied code,
  accepted/rejected diagnostics, and latched fault state; and
- the final hardware commit returned by that controller.

Do not attach another output, library, or peripheral to D3 during the run. D3
maps to PA2/TIM15 channel 1 in the pinned GIGA core. That target map is a reason
to select the pin, not physical proof that the uploaded board is producing the
expected signal.

## Predict before running

Write down predictions before connecting the probe:

1. At 50% duty, is D3 near a steady half-supply voltage, or does it alternate
   between digital LOW and HIGH?
2. If the period is about 2 ms, how much of each period should be HIGH at 25%,
   50%, and 75% duty?
3. What should a DMM report at 50%, and what information must it discard to
   produce that number?
4. Can a frequency counter measure a useful frequency at 0% or 100% duty?
5. Will a rejected byte change the waveform?
6. What physical evidence would distinguish PWM from the true DAC output used
   in a later lesson?

## Declared interface and policies

The sketch explicitly calls `analogWriteResolution(12)`, making valid output
codes `0..4095`. Resolution is global core state, so no other component may
silently change it.

The serial protocol consumes one byte at a time:

| Byte | Intent | Permille | Rounded 12-bit code | Expected evidence |
|---|---|---:|---:|---|
| `0` | request 0% | 0 | 0 | D3 remains LOW; no measurable PWM period |
| `1` | request 25% | 250 | 1024 | HIGH for about one quarter of each period |
| `2` | request 50% | 500 | 2048 | HIGH and LOW intervals approximately equal |
| `3` | request 75% | 750 | 3071 | HIGH for about three quarters of each period |
| `4` | request 100% | 1000 | 4095 | D3 remains HIGH; no measurable PWM period |
| `s` | report status | — | unchanged | one `STATUS` line |
| `?` | print help | — | unchanged | command list |
| CR or LF | ignore line ending | — | unchanged | no response |
| any other byte | reject and count | — | unchanged | one `REJECTED` line |

Half-code results round upward. Thus `4095 × 0.5 = 2047.5` becomes 2048;
75% becomes 3071 because `4095 × 0.75 = 3071.25`. These are output-code
rounding rules, not claims that a physical edge will have zero error.

The local ArduinoCore-mbed 4.6.0 implementation sets a newly created PWM
object's period to 2 ms, which implies 500 Hz. Treat **500 Hz as the pinned-core
expectation to measure**, not as evidence already obtained from this board.

## Architecture and data flow

```text
one received byte
       |
       v
decodePwmCommand()             pure: byte -> intent
       |
       +---- CR/LF ----------------------------> ignore
       +---- invalid --------------------------> rejected counter + report
       +---- s / ? ----------------------------> status / help
       |
       `---- duty request
                 |
                 v
         output controller      pure: prior model + intent -> next model/action
                 |
                 v
      mapPermilleToOutputCode() pure: request + maximum -> status + code
                 |
          +------+------+
          |             |
          v             v
       valid         invalid internal result
          |             |
          v             `-> latch fault -> force code 0
 analogWrite(D3, code)
          |
          v
       STM32 timer -> repeated LOW/HIGH waveform on D3
```

The decoder and mapper own no state and touch no hardware.
`OutputControllerModel` owns durable request, counter, and fault state. A pure
transition returns `WRITE_CODE`, `NO_WRITE`, or `FORCE_ZERO`; the sketch's
adapter is the only layer that turns that action into `analogWrite()`. Native
tests therefore establish that rejected bytes preserve the prior intent and
that internal faults latch and request zero without pretending to test a pin.
Formatting happens after the write; serial output can block, but it does not
generate the PWM edges—the timer continues independently.

`analogWrite()` returns no sensed result. Here, “applied code” means “the code
passed to the hardware adapter,” not “a waveform independently observed at
D3.” The scope capture closes that evidence gap.

### Startup boundary

`configurePwmSafeLow()` requests LOW before and after making D3 an output,
selects 12-bit write scaling, and applies code 0 **before** starting or waiting
for USB serial. The serial wait is bounded at 2 seconds. This source order states
the policy; only a captured startup trace can characterize physical transients.

The first `analogWrite(D3, 0)` may allocate the core's persistent
`mbed::PwmOut` object. That first-use allocation occurs during setup, before the
interactive command path. The preceding digital calls can also leave the
pinned core's cached `mbed::DigitalInOut` wrapper associated with D3. This
sketch never calls the digital API after handing the pin to PWM; later calls
reuse the cached `PwmOut`. The two cached wrappers are an implementation cost
and a reason not to mix pin owners, not two intended concurrent controllers.

## Trace `analogWrite()` through the pinned core

For ArduinoCore-mbed 4.6.0, follow this path in the installed board package:

```text
13_pwm_is_switched_time.ino
  analogWriteResolution(12)
  analogWrite(D3, code)
       |
       v
cores/arduino/wiring_analog.cpp
  write_resolution = bits
  percent = code / ((1 << write_resolution) - 1)
  new mbed::PwmOut(digitalPinToPinName(D3)) on first use
  pwm->period_ms(2)
  pwm->write(percent)
       |
       v
mbed::PwmOut -> STM32 PWM HAL -> TIM15 channel 1 -> PA2/D3
```

The 12-bit setting changes the integer-to-duty normalization. It does not turn
D3 into a DAC and does not mean that every pin supports PWM. The core attempts
to construct `PwmOut` for a non-DAC pin; an unsupported target pin can fail at
runtime. Successful compilation proves that the API and types were available,
not that a chosen physical pin produced PWM.

## The pure mapping contract

`mapPermilleToOutputCode(requested_permille, maximum_code)` returns a status and
a deterministic code:

- `maximum_code == 0` -> `InvalidMaximum`, code 0;
- request above 1000 permille -> `PermilleOutOfRange`, code 0;
- otherwise map both closed intervals and round to the nearest code.

The implementation decomposes `maximum_code` into quotient and remainder
before multiplication. It therefore supports `UINT32_MAX` without overflowing
an intermediate `maximum_code * requested_permille`. Native tests cover that
boundary even though this sketch deliberately uses the much smaller 4095
maximum accepted by its `analogWrite(int)` adapter.

Counters live outside the mapper. Rejecting one byte or four billion bytes
cannot alter a later mapping result; the tests make that separation explicit.

## Code tour

| Component | Responsibility |
|---|---|
| `pwm_command.*` | exhaustively tested byte-to-intent decoding; no state or pins |
| `output_mapping.*` | overflow-safe permille-to-code arithmetic and named failures |
| `output_controller.*` | pure durable transition, relational invariants, counters, hold/fault actions |
| `configurePwmSafeLow()` / `commitControllerAction()` | sole D3/global-resolution hardware adapter |
| `applyDutyRequest()` | compose a pure transition, commit its action, then report |
| `handleReceivedByte()` | route at most one delivered protocol byte |
| `host_tests/output_mapping_tests.cpp` | arithmetic, all 256 bytes, state corruption, counters, and latching |

The sketch contains wiring to Arduino. The three `.cpp` policy modules contain
no Arduino headers and are the same production code executed on the host.

## Build and native test

From this lesson directory, run the pure host test with strict warnings:

```bash
mkdir -p build/host
g++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  output_mapping.cpp output_controller.cpp pwm_command.cpp \
  host_tests/output_mapping_tests.cpp \
  -o build/host/output_mapping_tests
./build/host/output_mapping_tests
```

Compile for the pinned board target from the repository.s `Giga R1/Learning` directory:

```bash
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  --build-path build/arduino/13_pwm_is_switched_time \
  lessons/13_pwm_is_switched_time
```

A green host test establishes the pure arithmetic, exhaustive byte-decoding,
transaction/hold, saturating-counter, corrupt-state, and fault-latching cases.
A green board compile establishes source compatibility with the selected core.
Neither is a waveform measurement.

## Run and collect evidence

1. Wire the powered-off board and instrument according to the Stage 2 hardware
   guide, then inspect the connections before powering it.
2. Upload the sketch and open the serial monitor at 115200 baud.
3. Send `s`; record the initial code 0 and zero counters.
4. Send `1`, `2`, and `3` separately. For each stable setting, capture several
   cycles and record period, frequency, HIGH time, LOW time, and measured duty.
5. Send an invalid byte such as `x`, then `s`. Confirm the rejection counter
   changed by one while the last valid request, code, and waveform did not.
6. Send `0` and `4`; verify steady LOW and HIGH levels. Do not invent a frequency
   reading for a waveform with no repeated edge.
7. If using an LED, compare perceived brightness. If using a DMM, record its
   reading alongside—not instead of—the waveform capture.

Suggested evidence table:

| Command | Code | Period | Frequency | HIGH time | LOW time | Duty | DMM (optional) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `1` | 1024 | pending | pending | pending | pending | pending | pending |
| `2` | 2048 | pending | pending | pending | pending | pending | pending |
| `3` | 3071 | pending | pending | pending | pending | pending | pending |

Report instrument model, probe attenuation, threshold method, timebase, firmware
core version, and uncertainty/tolerance. “About 500 Hz” without the captured
period and method is not a completed result.

### Why a DMM is not enough

Many DMMs integrate or filter a PWM waveform and display a value related to its
average. That can be useful evidence about average behavior under a particular
meter and load, but it hides edge levels, period, duty, ringing, and glitches.
The display can resemble an analog voltage even while D3 spends nearly all of
its time at two digital levels. Use a scope or logic analyzer to answer the
lesson's main question.

## Fault policy

Malformed external bytes are ordinary protocol errors: increment the saturating
`rejected_byte_count`, report the byte in hexadecimal, and preserve the last
valid duty.

A non-`Ok` result from the mapper is different. All duty commands emitted by
the decoder and the configured nonzero maximum should be valid, so such a
result violates an internal contract. The sketch latches the first fault,
forces output code 0, ignores later duty requests, and continues to serve `s`
and `?` for diagnosis. Reset is the only recovery in this lesson.

## Failure diagnosis

| Observation | Likely class | Checks |
|---|---|---|
| sketch does not compile | tool/code | confirm FQBN and pinned core; do not infer PWM support from a different board build |
| no serial text | tool/USB | data-capable cable, correct port, bounded-wait timing, reset once monitor is open |
| `REJECTED` after a valid digit | protocol | ensure a single ASCII `0`–`4`; line endings themselves are ignored |
| counter changes and duty also changes after `x` | code | this contradicts the pure decoder/commit boundary; rerun host tests and inspect local edits |
| D3 remains LOW at `2` with no fault | electrical/target | verify probe node and ground, uploaded target, D3 selection, then inspect with a second instrument |
| apparent half voltage but no edge evidence | measurement | the DMM is averaging; use a scope/logic analyzer |
| wrong duty but near-2 ms period | mapping/measurement | compare reported code, threshold choice, probe setup, and HIGH/period calculation |
| correct duty but unexpected frequency | core/timing | record the measured value and core version; trace `period_ms(2)` and check for another timer owner |
| `FAULT_LATCHED` | internal policy | record mapping status, confirm maximum and decoder bounds, reset only after explaining the violated invariant |

Serial printing is allowed to block in this lesson. The hardware timer should
continue producing edges, but the command response time is not budgeted. Input
is handled one delivered byte per loop; transport-buffer overflow is outside
the rejected-byte counter and must not be mistaken for a complete loss metric.

## Exercises

1. **Explain, then calculate:** for the measured period, calculate predicted
   HIGH time at 25%, 50%, and 75%; compare residuals with the captures.
2. **Make rounding visible:** add a pure test for a small maximum where an exact
   half-code occurs, then explain the tie policy without referring to PWM.
3. **Add one command deliberately:** add byte `5` for 125 permille. Update the
   decoder test, help text, evidence table, and expected rounded code before
   touching the sketch adapter.
4. **Distinguish construction and runtime faults:** first inspect the host case
   that sends 1001 permille to a ready controller; that transition returns
   `FORCE_ZERO`. Then temporarily set `PWM_MAXIMUM_CODE` to zero. Predict the
   construction-time `MAPPING_FAILURE/INVALID_MAXIMUM` in the initial status,
   the setup adapter's independent LOW command, and the first digit's
   `IGNORED_FAULT`/no-write response. Observe those distinct events, restore
   4095, and rerun all tests.
5. **Separate average from waveform:** add an RC low-pass only after calculating
   its cutoff and checking the Stage 2 hardware guide. Capture both the raw D3
   PWM and filtered node; do not call the filtered result a DAC.
6. **Explore timer ownership later:** use direct `mbed::PwmOut` in a separate
   experiment to change period. First identify every output sharing TIM15 and
   state what a period change could affect.

## Completion gate

Do not mark the lesson complete after upload alone. Complete it when you can:

- explain why `analogWrite()` is a misleading name on D3 and trace the call to
  `mbed::PwmOut` and TIM15;
- identify the owners of D3, global write resolution, pure controller model,
  hardware commit action, and serial protocol;
- derive codes 1024, 2048, and 3071 from the rounding contract;
- provide captured period/frequency/HIGH/LOW/duty evidence for 25%, 50%, and
  75%, including instrument method and uncertainty;
- demonstrate that a rejected byte increments its counter without changing the
  captured waveform or last valid duty;
- explain why steady 0%/100% and a DMM average do not prove a 500 Hz waveform;
- intentionally trigger and diagnose the named fault exercise, then restore the
  default defined-zero configuration; and
- implement one exercise change with its corresponding test and updated
  prediction rather than requesting a replacement sketch.

The expected physical rows remain pending until they are measured on the actual
board. That evidence—not the word “analog,” a successful compile, or a visually
dim LED—answers the main question.

Next: [Lesson 14 — True DAC output](../14_true_dac_output/README.md).

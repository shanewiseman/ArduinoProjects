# Lesson 14 — True DAC output

## Main question

How can the same Arduino `analogWrite()` call mean timer-driven PWM on D3 in
Lesson 13, yet select true digital-to-analog converter hardware on physical
DAC0 (`A12`/`DAC_0`) here?

The answer is in the pin, the board variant table, and the core's dispatch
path—not in the function name. This lesson traces that path and then requires
physical evidence. A successful function call is only a command; it is not a
measurement of the output voltage.

## Hardware and prerequisites

- completed Lesson 13, including its D3 scope captures;
- Arduino GIGA R1 WiFi and USB-C data cable;
- DMM suitable for 0–3.3 V DC;
- oscilloscope and suitable ×10 probe strongly recommended; and
- optional 1 kΩ resistor and jumper wire for the separately enabled A1
  loopback experiment.

Use the DAC0 and instrument instructions in the
[Stage 2 hardware guide](../../docs/stage-2-hardware.md). Disconnect every
source of board power before making or moving connections.

For every run of this lesson:

- **unplug the 3.5 mm audio jack** because the board routes the DAC channels
  into its audio-output circuitry;
- leave AREF physically unconnected and use the board's default reference;
- connect an instrument ground only to GIGA GND; and
- attach no LED, speaker, headphones, motor, or other low-impedance load to
  DAC0. An LED observation belongs on the current-limited PWM circuit from
  Lesson 13, not on this analog output.

A high-impedance DMM or scope observes DAC0 relative to GND. The optional A1
loopback is disabled in the distributed firmware and must not be wired until
the dedicated procedure below.

### Ownership

The sketch is the only owner of:

- DAC0/A12 and DAC channel 1's output function;
- the process-global Arduino write-resolution setting;
- A1 and the process-global read-resolution setting **only when loopback is
  explicitly enabled**;
- the pure output-controller model containing last request, reported code,
  counters, and latched fault state;
- separate optional-loopback diagnostic state; and
- the one-byte serial protocol.

Do not run the audio subsystem, another DAC library, or any other owner of
DAC0 during this lesson. Do not attach another source to DAC0 or A1.

## Predict before running

Write down answers before connecting an instrument:

1. For command `2`, will DAC0 alternate between LOW and HIGH every 2 ms, or
   settle near one intermediate level?
2. What 12-bit codes should 25%, 50%, and 75% map to under the Lesson 13
   rounding contract?
3. If the active reference were exactly 3.3 V and the transfer ideal, what
   voltages would those three codes imply? Which assumptions make that only a
   model?
4. Should a frequency counter find the approximately 500 Hz carrier seen on
   D3 in Lesson 13?
5. What remains unchanged after malformed byte `x`?
6. What should `r` print in the default build, and should it touch a floating
   A1?
7. Why can a DAC0-to-A1 code comparison be useful without being an independent
   calibration?

## Declared interface and policies

The sketch calls `analogWriteResolution(12)` before its first output write.
Its requested output-code interval is therefore `0..4095`. It configures DAC0
to code 0 before opening or waiting for USB serial. The wait for a host is
bounded at 2 seconds.

The serial protocol consumes one byte at a time:

| Byte | Intent | Permille | Rounded 12-bit code | Firmware effect |
|---|---|---:|---:|---|
| `0` | request 0% | 0 | 0 | command DAC0 code 0 |
| `1` | request 25% | 250 | 1024 | command DAC0 code 1024 |
| `2` | request 50% | 500 | 2048 | command DAC0 code 2048 |
| `3` | request 75% | 750 | 3071 | command DAC0 code 3071 |
| `4` | request 100% | 1000 | 4095 | command DAC0 code 4095 |
| `r` | optional readback | — | unchanged | default: report disabled and take no sample |
| `s` | report status | — | unchanged | print one `STATUS` line |
| `?` | print help | — | unchanged | print command list |
| CR or LF | line ending | — | unchanged | ignore |
| any other byte | malformed input | — | unchanged | count and report rejection |

Half-code results round upward. Thus 50% of 4095 becomes 2048, while 75%
becomes 3071. The same pure mapper and output-controller files used by Lesson
13 are copied here byte-for-byte and enforced by the aggregate copy check.
That intentionally holds requested percentages, rounding, counter, hold, and
fault policies constant while the decoder extension and output hardware
change.

`ENABLE_ADC_LOOPBACK` is `false`. With that setting, `r` prints
`loopback_enabled=0 sample_taken=0` and does **not** call `analogRead(A1)`.
Reading an unwired, floating A1 would create a number without a defined input
signal, so the default program refuses to manufacture that evidence.

## Architecture and control flow

```text
one received byte
       |
       v
decodeDacCommand()             pure: byte -> intent
       |
       +---- CR/LF ----------------------------> ignore
       +---- invalid --------------------------> rejected counter + report
       +---- s / ? ----------------------------> status / help
       +---- r --------------------------------> disabled report OR one A1 read
       |
       `---- level request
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
          v             `-> latch fault -> force DAC code 0
 analogWrite(DAC_0, code)
          |
          v
 core DAC-table match -> mbed::AnalogOut -> STM32 DAC1 channel 1 -> PA4/DAC0
```

The decoder and mapper own no state and touch no hardware.
`OutputControllerModel` owns durable command, counter, and fault state. Its
pure transition returns `WRITE_CODE`, `NO_WRITE`, or `FORCE_ZERO`; only the
sketch adapter calls `analogWrite()`. Native tests therefore cover commit,
rejection, corruption, saturating counters, forced-zero, and fault-latching
policies without pretending to test voltage. Separate `LoopbackState` owns
only optional observer diagnostics. A readback never changes the controller
or DAC code. Serial formatting happens after the DAC command.

### Startup boundary

`configureDacDefinedZeroCode()` selects 12-bit write scaling and invokes
`analogWrite(DAC_0, 0)` before `Serial.begin()` and before the bounded serial
wait. This is a source-level startup policy, not proof that a physical startup
transient is absent. Capture power-up with a scope if that transient matters to
a future load. “Defined zero code” is not a universal safety conclusion and,
for the buffered DAC, need not measure exactly GND.

The first DAC write may lazily allocate the core's persistent
`mbed::AnalogOut` object. That first-use work occurs in setup, not in the first
interactive level request. The public `analogWrite()` API returns `void`, so
the sketch cannot obtain confirmation that the pin reached the requested
voltage. `applied_output_code` means “code passed to the output adapter.” Each
`APPLIED` line therefore includes `physical_measurement_pending=1`.

## Why this pin selects a DAC

For the pinned `arduino:mbed_giga@4.6.0` core, trace this path:

```text
pins_arduino.h
  DAC_0 -> A12 -> digital pin index 84
                         |
variant.cpp              v
  g_APinDescription[84] -> PA4
  g_AAnalogOutPinDescription[0] -> PA4 / DAC1_OUT1
                         |
wiring_analog.cpp        v
  analogWrite(pin_size_t pin, int value)
    compare digitalPinToPinName(pin) with every DAC-table entry
    PA4 matches -> analogWriteDAC(PA4, value, index 0) -> return
                         |
                         v
  normalize value by (2^write_resolution - 1)
  construct/reuse mbed::AnalogOut(PA4)
  AnalogOut::write(normalized_fraction)
                         |
                         v
  STM32H747 DAC1 channel 1 -> PA4 -> board DAC0 header/audio route
```

The early return after the DAC-table match is decisive: DAC0 never reaches the
fallback `mbed::PwmOut` branch. On Lesson 13's D3, PA2 does not match an entry
in `g_AAnalogOutPinDescription`, so the core creates/reuses `mbed::PwmOut` and
sets a 2 ms PWM period. The source-level comparison is:

| Call | Variant-table result | Core object | Physical hypothesis to test |
|---|---|---|---|
| `analogWrite(D3, 2048)` | no DAC match | `mbed::PwmOut` | repeated digital edges, near 50% duty |
| `analogWrite(DAC_0, 2048)` | PA4 DAC match | `mbed::AnalogOut` | settled intermediate analog level |

Compilation proves both calls fit the API. Only instrument captures establish
what the actual board produced.

Pinned implementation references:

- [ArduinoCore-mbed 4.6.0 GIGA pin declarations](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/variants/GIGA/pins_arduino.h)
- [ArduinoCore-mbed 4.6.0 GIGA variant tables](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/variants/GIGA/variant.cpp)
- [ArduinoCore-mbed 4.6.0 analog dispatch](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/cores/arduino/wiring_analog.cpp)

## Code width is not analog accuracy

Twelve-bit resolution declares 4096 command codes and the normalization used
by the core. For an ideal unipolar converter, a useful prediction model is

```text
predicted voltage = active reference voltage * code / 4095
```

That equation does not establish the active reference's exact voltage, output
offset, gain error, integral or differential nonlinearity, noise, settling,
effective number of bits, or load response. Those require specifications and
measurements. A 12-bit command is not a claim of 12 accurate bits.

The STM32H747 datasheet characterizes its DAC output buffer with load and
reference conditions; it does not promise rail-to-rail output. Codes 0 and
4095 remain valid commands, but measured endpoint voltages need not equal
exactly GND and 3.3 V. Begin physical comparison with `1`, `2`, and `3`, away
from both rails. Do not classify expected endpoint headroom as a mapping bug.

Relevant hardware sources are linked from the
[Stage 2 voltage/reference contract](../../docs/stage-2-hardware.md#voltage-and-reference-contract),
including the GIGA manual and STM32H747 DAC tables.

## Code tour

| Component | Responsibility |
|---|---|
| `dac_command.*` | exhaustively tested byte-to-level/status/help/readback intents |
| `output_mapping.*` | byte-identical Lesson 13 normalized-code arithmetic |
| `output_controller.*` | byte-identical Lesson 13 transition/counter/fault policy |
| `adc_sample.*` | byte-identical Lesson 08 signed boundary for optional A1 reads |
| `configureDacDefinedZeroCode()` / `commitControllerAction()` | sole DAC0/global-write-resolution adapter |
| `prepareOptionalLoopback()` / `reportOptionalReadback()` | conditional A1/read-resolution observer; never mutates DAC controller |
| `applyLevelRequest()` | obtain a pure action, commit it, then report commanded evidence |
| `host_tests/dac_output_tests.cpp` | mapping, all 256 bytes, controller corruption/counters/latching |

The copied mapper/controller deliberately hold software policy constant with
Lesson 13. The changed pin adapter and optional observer are therefore visible
as the experiment's new boundaries.

## Build and native test

From this lesson directory, compile the pure mapper, controller, and decoder
with strict host warnings:

```bash
mkdir -p build/host
g++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  output_mapping.cpp output_controller.cpp dac_command.cpp \
  host_tests/dac_output_tests.cpp \
  -o build/host/dac_output_tests
./build/host/dac_output_tests
```

Compile for the pinned board target from the repository's `Giga R1`
directory:

```bash
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  --build-path build/arduino/14_true_dac_output \
  lessons/14_true_dac_output
```

The host test exhaustively classifies all 256 input bytes and covers
endpoint/quarter-point mapping, invalid inputs, controller commit/hold/fault
transitions, saturating diagnostics, corrupt state, and an overflow-safe
`UINT32_MAX` boundary. Passing it establishes pure software contracts. Passing
the board compile establishes compatibility with the selected core. Neither
result is voltage or waveform evidence.

## Run and compare physical evidence

1. With all power disconnected, confirm the audio jack is empty and attach the
   DMM or scope as specified in the Stage 2 hardware guide: signal to DAC0,
   reference/ground to GIGA GND.
2. Power the board, upload, and open the serial monitor at 115200 baud.
3. Send `s`; record code 0, zero counters, `loopback_enabled=0`, and
   `adc_warmup_performed=0`.
4. Send `1`, `2`, and `3`. After each level settles, record the reported code,
   DMM voltage, scope mean or level, ripple/noise observation, and method.
5. Change the scope timebase to match Lesson 13's D3 captures. Look explicitly
   for repeated transitions and a 2 ms period; record their absence or any
   observed periodic content rather than merely writing “analog.”
6. Send `x`, then `s`. Confirm the rejection count increments while the code
   and physical level remain unchanged.
7. Send `0` and `4` last. Record endpoint behavior without assuming either
   endpoint must reach a supply rail.
8. Send `r`. Confirm the default build reports disabled, takes no sample, and
   leaves all output state unchanged.

Suggested evidence table:

| Command | Code | Ideal fraction of reference | DMM voltage | Scope level/mean | Repeated edges or ripple | Method/uncertainty |
|---|---:|---:|---:|---:|---|---|
| `1` | 1024 | 0.2501 | pending | pending | pending | pending |
| `2` | 2048 | 0.5001 | pending | pending | pending | pending |
| `3` | 3071 | 0.7499 | pending | pending | pending | pending |
| `0` | 0 | endpoint model | pending | pending | pending | pending |
| `4` | 4095 | endpoint model | pending | pending | pending | pending |

Add a side-by-side Lesson 13 comparison:

| 50% request | Reported code | DMM result | Scope shape | Repetition/period |
|---|---:|---:|---|---|
| D3 PWM | 2048 | prior evidence | LOW/HIGH switching expected | prior measured value |
| DAC0 true DAC | 2048 | pending | settled level expected | pending observation |

A DMM might display similar average voltages for D3 PWM and DAC0. That does
not make the waveforms equivalent. The scope distinguishes a time average of
digital edges from a converter's analog level. Report instrument model, range,
probe attenuation, coupling, bandwidth limit, sample/timebase choices, core
version, and uncertainty.

## Optional A1 loopback: consistency, not calibration

Leave `ENABLE_ADC_LOOPBACK=false` for the main experiment. To enable the
optional observation, follow this sequence exactly:

1. Send `0`, disconnect USB and every other power source, and confirm the board
   is unpowered.
2. Confirm the audio jack is unplugged and AREF is unconnected.
3. Wire only:

   ```text
   GIGA DAC0 ---- 1 kΩ ---- GIGA A1
   GIGA GND ---------------- common measurement reference
   ```

4. Confirm nothing else drives or loads DAC0 or A1. The resistor offers modest
   contention protection; it is not permission for another output owner.
5. Change `ENABLE_ADC_LOOPBACK` to `true`, rebuild, upload, and inspect the
   startup `STATUS`. The sketch now calls `analogReadResolution(12)` and takes
   one discarded A1 warm-up read during setup through the byte-identical
   Lesson 08 signed ADC validator.
6. Start with command `2`, then send `r`. Each `r` performs exactly one A1
   conversion, reports `VALID`, `READ_ERROR`, `OUT_OF_RANGE`, or
   `INVALID_RESOLUTION`, and on success reports the ADC code, commanded DAC
   code, and signed code delta without changing the DAC.
7. Repeat for `1` and `3`, and compare the same node with a DMM. Power down
   before removing the wire, then restore `ENABLE_ADC_LOOPBACK=false`.

This connection is a **spec-derived consistency check**, not a published GIGA
calibration fixture. Both converters depend on the board's reference and share
board-level error sources; ADC error, DAC error, resistor/wiring effects, and
noise combine in the code delta. Agreement cannot prove either converter's
absolute accuracy, and disagreement does not identify which contributor is at
fault. An independently characterized meter adds evidence the loopback cannot.

Reusing the canonical validator preserves the signed `analogRead()` failure
boundary and keeps readback error vocabulary consistent with Lessons 08–12.
The optional observer still has its own counters because it does not own the
DAC controller.

The warm-up read separates the core's first-use `mbed::AnalogIn` construction
from requested observations. It is not calibration, filtering, averaging, or
a promise that the next sample is more accurate.

## Fault policy and evidence boundaries

A malformed external byte is a protocol error. The sketch saturating-increments
`rejected_byte_count`, reports the byte in hexadecimal, and preserves the last
valid requested level and DAC code.

A non-`Ok` mapper result is an internal contract violation: the decoder emits
only `0..1000` permille and the configured maximum is normally 4095. The
controller latches the first mapping fault, requests DAC code 0, ignores later
level requests, and continues to serve `s`, `?`, and `r` for diagnosis. A
board reset/restart is the only recovery in this lesson. Code zero is a
defined unloaded-lab fallback, not a general load safety assertion.

An invalid optional ADC result is an observer failure. It increments
`invalid_readback_count`, reports `READBACK_ERROR`, and deliberately leaves DAC
state unchanged. Keeping actuator faults, protocol rejections, and observer
failures separate makes their ownership and recovery policies testable.

There are three evidence layers:

1. native tests show that pure input-to-intent and request-to-code contracts
   behave as declared;
2. serial state shows what firmware requested and counted; and
3. DMM/scope observations show what happened at the physical pin.

Do not substitute one layer for another.

## Failure diagnosis

| Observation | Likely class | Checks |
|---|---|---|
| sketch does not compile | tool/code | confirm FQBN, core 4.6.0, exact lesson folder, and unchanged mapper copies |
| no serial text | USB/tool | data-capable cable, correct port, bounded-wait timing, reset once monitor is open |
| `REJECTED` after a digit | protocol | send one ASCII `0`–`4`; configured CR/LF is ignored |
| `r` returns a changing code in the default build | code/configuration | default must print `sample_taken=0`; inspect `ENABLE_ADC_LOOPBACK` and uploaded binary |
| DAC0 remains near zero after `2`, no fault | wiring/target/load | verify physical DAC0 rather than D3/A0, common GND, audio unplugged, no low-impedance load, correct board target |
| DAC0 shows 500 Hz LOW/HIGH switching | pin/firmware | confirm `DAC_OUTPUT_PIN = DAC_0`, variant/core version, and that the Lesson 14 binary was uploaded |
| midpoint is plausible but endpoints miss rails | ordinary DAC limitation | review buffered-DAC conditions; do not force a rail-to-rail assumption |
| reported code changes but meter does not | evidence/electrical | check meter mode/range/leads and node, then verify with a second instrument |
| noisy or periodic DAC trace | measurement/resource/load | remove external loads, inspect probe grounding/bandwidth, stop audio owners, record rather than hide the waveform |
| loopback differs from command | mixed ADC/DAC/reference | compare DMM at the same node, verify 1 kΩ wiring/A1, collect repeated evidence; do not assign all error to the DAC |
| `FAULT_LATCHED` | internal policy | record mapping status, inspect maximum/decoder bounds, explain the violated invariant before reset |

Serial printing may wait for transport buffering. This lesson makes no command
latency guarantee. It handles at most one delivered byte per loop, and its
rejection counter is not a USB buffer-loss counter.

## Exercises

1. **Explain dispatch from source:** annotate the exact three comparisons that
   turn `DAC_0` into PA4, find PA4 in `g_AAnalogOutPinDescription`, and return
   through `analogWriteDAC()` before the PWM branch.
2. **Compare equal codes:** using your own Lesson 13 captures, explain why code
   2048 can produce two physically different signals without an API type
   error.
3. **Quantify a model:** measure the active reference and compute ideal
   predictions for codes 1024, 2048, and 3071. Report residuals without calling
   them DAC error until instrument, reference, and load contributions are
   bounded.
4. **Distinguish construction and runtime faults:** inspect the host case that
   sends 1001 permille to a ready controller and returns `FORCE_ZERO`. Then set
   `DAC_MAXIMUM_CODE` to zero temporarily. Predict the construction-time
   `MAPPING_FAILURE/INVALID_MAXIMUM` in initial status, the setup adapter's
   independent zero-code command, and the first digit's
   `IGNORED_FAULT`/no-write response. Observe, restore 4095, and rerun both
   builds.
5. **Enable loopback safely:** complete the powered-off procedure above and
   explain why the resulting delta is consistency evidence, not independent
   calibration. Restore the default afterward.
6. **Add one protocol command:** add a 12.5% request. Change the decoder test,
   help, expected mapping, and evidence table before changing the adapter.
7. **Characterize settling later:** define a trigger, voltage band, load,
   sample bandwidth, and pass criterion before attempting a settling-time
   measurement. Do not infer settling from one DMM display.

## Completion gate

Do not mark this lesson complete after upload alone. Complete it when you can:

- explain why DAC0/A12 selects `mbed::AnalogOut` while D3 selects
  `mbed::PwmOut`, including the variant-table match and early return;
- identify ownership of DAC0, global write resolution, pure controller model,
  hardware commit action, serial, and the conditional ownership of A1/read
  resolution;
- derive codes 1024, 2048, and 3071 from the unchanged mapping contract;
- explain why a 12-bit code width is not 12-bit accuracy and why buffered DAC
  endpoint voltages are not assumed rail-to-rail;
- provide DMM and scope evidence at 25%, 50%, and 75%, including method and
  uncertainty, and compare it directly with Lesson 13's PWM evidence;
- demonstrate that a malformed byte changes only its rejection counter;
- show that default `r` takes no floating A1 sample;
- explain the `void` API evidence gap between a commanded code and measured
  voltage;
- intentionally trigger and diagnose the named mapping-fault exercise, then
  restore code 4095 and rerun strict tests; and
- if loopback is attempted, follow the power-off wiring procedure, validate
  one A1 conversion per `r`, compare it with a meter, and state why it is not
  independent calibration.

Physical evidence remains pending until it is collected on the actual board.
The source trace predicts a true DAC; the instrument record demonstrates it.

Next: [Lesson 15 — Calibrated signal console](../15_calibrated_signal_console/README.md).

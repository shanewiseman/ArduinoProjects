# Lesson 08 — Triggered raw ADC observer

## Main question

What does one ADC conversion actually return, and which assumptions must be
checked before software accepts that return as a measurement?

This lesson has one primary concern: **a trusted boundary around one
synchronous ADC conversion**. Each `s` command requests exactly one numbered
conversion, preserves the signed API return, and validates it before software
calls it a code. There is no periodic sampler, batch statistic, filter,
calibration equation, or voltage conversion yet.

## Hardware and prerequisites

- completed the Stage 1 learning gate;
- the potentiometer circuit in
  [Stage 2 hardware](../../docs/stage-2-hardware.md#lesson-08-potentiometer-circuit);
- GIGA powered and programmed through a data-capable USB-C cable;
- nothing connected to AREF, 5 V, DAC0/DAC1, or the audio jack.

The required wiring is:

```text
3V3 ---- 10 kΩ potentiometer ---- GND
                  |
                wiper ---- 1 kΩ ---- A0
```

Disconnect power before changing it. Do not substitute 5 V for 3V3.

## Predict before running

Write down answers before opening Serial Monitor:

1. How many distinct codes fit in a 12-bit unsigned result?
2. What are the smallest and largest valid 12-bit codes?
3. Must a stationary potentiometer produce exactly the same code every time?
4. Should the warm-up read consume sequence number zero?
5. What would happen if an `analogRead()` error value of `-1` were converted to
   an unsigned 16-bit integer before checking it?
6. Does a code of 2048 prove that A0 is at exactly half of 3.3 V?

## Enough code-range vocabulary to validate one return

The sketch explicitly requests:

```cpp
analogReadResolution(12);
```

Twelve output bits provide `2^12 = 4096` code values:

```text
lowest valid code                       highest valid code
        0         1       ...                  4095
        |---------|-----------------------------|
             adjacent analog ranges map into adjacent bins
```

An ADC presents a continuous input range as discrete codes. That fact is
needed here only to define a legal 12-bit result. Lesson 09 owns the deeper
questions about bin width, repeated-sample distributions, precision, noise,
and what finite statistics can establish.

Bit count describes the width of the returned code, not guaranteed accuracy.
Offset, gain error, nonlinearity, reference uncertainty, source behavior, and
noise remain. This lesson prints no voltage because the active reference has
not been measured or calibrated. “Approximately midscale” is a defensible raw
observation; “exactly 1.650 V” is not evidence produced by this sketch.

The official GIGA `analogRead()` reference documents a 10-bit compatibility
default and output resolution up to 16 bits. Relying on that default would make
the code range implicit, so this lesson chooses 12 bits in source and validates
every return against 0–4095.

## Architecture

```text
potentiometer position
        |
        v
      A0 voltage ---- `analogRead(A0)` ---- signed `int` return
                                                |
                                                v
                                  `validateAdcSample()`
                                     /      |       \
                                  valid   negative   too large
                                     |       |          |
                                     v       v          v
                              VALID code  READ_ERROR  OUT_OF_RANGE
                                     \       |          /
                                      sequence + CSV row
                                              |
                                          USB serial
```

Control flow is deliberately separate from data validation:

```text
loop() reads one available command byte
             |
       +-----+-----+
       |           |
      `s`         `?`
       |           |
 one ADC read   help text only
       |
 one numbered row
```

No timer initiates sampling. USB reception merely queues command bytes; the
conversion occurs when `loop()` handles an `s`. This is appropriate for
learning individual codes, not for claiming a controlled sample period.
Sampling cadence and gap evidence belong to a later lesson.

## State and ownership

| State/resource | Owner | Contract |
|---|---|---|
| `nextSequence` | sample reporter | increments once for every requested read, including a reported failure |
| A0 | classic ADC adapter | read only by `analogRead()`; never driven as an output |
| ADC output resolution | Arduino analog API | set once to 12 bits before warm-up or numbered reads |
| signed raw return | `validateAdcSample()` boundary | checked before any unsigned conversion or range-dependent shift |
| USB receive buffer | Arduino core | `loop()` consumes one byte per pass; newline and whitespace are ignored |
| `AnalogIn` object | pinned ArduinoCore-mbed implementation | lazily allocated and retained by the core on the first A0 read |

The pure validator has no Arduino dependency. It can be compiled and tested on
the host while `analogRead()` remains in the thin hardware adapter.

## Why the signed validation boundary exists

For the pinned core, `analogRead()` returns an `int` and uses `-1` for an
invalid pin or mapping. This ordering is safe:

```text
signed result -> reject negative -> compare with maximum -> accept
```

This ordering is not:

```text
signed -1 -> convert to uint16_t -> 65535 -> looks like a very large code
```

`validateAdcSample()` also rejects a resolution below 1 or above the GIGA's
documented 16-bit maximum **before** calculating `(1 << bits) - 1`. That avoids
using an invalid shift to validate the very setting that controls the shift.

For the lesson's 12-bit contract:

| Input to validator | Status | Reason |
|---:|---|---|
| `-1` | `READ_ERROR` | negative core return is not a measurement |
| `0` | `VALID` | lower endpoint is representable |
| `4095` | `VALID` | upper endpoint is representable |
| `4096` | `OUT_OF_RANGE` | requires more than 12 bits |
| any code with bit count 0 or 17 | `INVALID_RESOLUTION` | outside the course's GIGA contract |

The host tests execute these boundaries. `OUT_OF_RANGE` and
`INVALID_RESOLUTION` should not occur in the restored sketch; keeping them
visible turns a changed assumption into evidence rather than silent bad data.

## The warm-up is not sample zero

ArduinoCore-mbed 4.6.0 creates an Mbed `AnalogIn` object the first time a pin is
read and retains that object for later calls. The sketch therefore performs one
named warm-up conversion in `setup()`:

```text
# warmup raw_code=2037 status=VALID
```

That read is printed separately and does not increment `nextSequence`. It moves
known one-time software construction outside the requested series. It does not
calibrate the reference, prove settling, discard “bad hardware,” or promise that
the next code will match.

This is a version-pinned implementation observation, not a universal Arduino
API guarantee. See the tagged
[core implementation](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/cores/arduino/wiring_analog.cpp).

## Code tour

| File/function | One responsibility |
|---|---|
| `adc_sample.h` | declare the signed validation boundary and result vocabulary |
| `validateAdcSample()` | reject invalid bit counts, negative reads, and out-of-range codes in a safe order |
| `adcSampleStatusName()` | map status values into stable diagnostic labels |
| `takeRequestedSample()` | perform one hardware read, validate it, and assign one sequence number |
| `printSample()` | format only the three declared data fields |
| `printHelp()` | report the two-command protocol using `#` diagnostic lines |
| `setup()` | bound the USB wait, set resolution, perform/report warm-up, and print the CSV header |
| `loop()` | consume at most one command byte and dispatch it without a timer or `delay()` |
| `host_tests/adc_sample_tests.cpp` | execute the signed, endpoint, range, and invalid-resolution cases without hardware |

`Serial.print()` can still wait on buffering or host progress; “no `delay()`”
does not make USB output a hard real-time path. This lesson makes no such timing
claim.

## Run the pure tests

From the repository root:

```sh
mkdir -p /tmp/giga-r1-host-tests
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/08_adc_observer/adc_sample.cpp" \
  "Giga R1/Learning/lessons/08_adc_observer/host_tests/adc_sample_tests.cpp" \
  -o /tmp/giga-r1-host-tests/adc_sample_tests
/tmp/giga-r1-host-tests/adc_sample_tests
```

Expected result:

```text
All ADC sample tests passed
```

These tests prove the pure classification policy. They do not exercise the ADC,
board wiring, core pin mapping, reference, or USB connection.

## Build and observe

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/08_adc_observer"
```

Upload, then open Serial Monitor at 115200 baud. Startup resembles:

```text
# Lesson 08 triggered raw ADC observer
# warmup raw_code=2037 status=VALID
# commands: s = take one sample, ? = show this help
# data columns: sequence,raw_code,status
sequence,raw_code,status
```

Send `s` for each requested observation. A monitor configured to append a line
ending is fine because carriage return and newline are ignored:

```text
0,2039,VALID
1,2041,VALID
2,2038,VALID
```

Send `?` to repeat the help without consuming a sequence number. Lines beginning
with `#` are diagnostics; the header and numbered rows are the CSV data.

### Evidence run

1. Put the knob near its center and request ten samples without moving it.
2. Move near the GND end and request ten more.
3. Move near the 3V3 end and request ten more.
4. Turn very slowly through a small arc and look for integer steps.
5. Save the complete log with board package `arduino:mbed_giga@4.6.0` recorded.

Expect codes near zero, midscale, and full scale respectively, but do not edit
the log to replace observations with ideal values. Repeated stationary samples
may vary. Failure to reach exactly 0 or 4095 is evidence for later electrical
measurement and calibration, not proof that a bit is missing.

## What this evidence does and does not establish

The observer can establish:

- whether A0 returns signed values inside the declared 12-bit code range;
- the approximate raw-code regions reached at several knob positions;
- whether repeated readings are perfectly stable at the human-observed scale;
- whether each command receives its own sequence identity and status.

It cannot establish:

- voltage, because no reference or input voltage has been measured;
- accuracy or effective number of bits from the nominal 12-bit setting;
- a sample rate, because USB commands are not a sampling clock;
- fast noise spectrum or transient behavior from hand-triggered conversions;
- worst-case conversion or serial latency;
- that the warm-up improves analog accuracy.

## Failure diagnosis

Disconnect power before touching wiring. Use resistance/continuity mode only on
an unpowered circuit.

| Observation | Likely class | Safe first check |
|---|---|---|
| no startup text | USB port, baud, upload, or bounded-start timing | confirm the selected GIGA port and 115200 baud, then reset without rewiring |
| `s` gives no row | monitor sent a different character or wrong port is open | send lowercase `s`; use `?` and inspect whether help returns |
| always near 0 | wiper at GND end, A0 shorted to GND, wrong potentiometer terminals | power off; verify wiper identity and A0 path through the 1 kΩ resistor |
| always near 4095 | wiper at 3V3 end, A0 shorted to 3V3, wrong terminals | power off; inspect breadboard rows before measuring DC voltage |
| values jump widely at every position | floating/loose wiper, poor ground, damaged pot, or real interference | power off; reseat GND, wiper, resistor, and A0; then repeat without other attachments |
| `READ_ERROR` | core rejected the pin/mapping or code no longer reads the declared pin | restore `ADC_INPUT_PIN = A0`, rebuild for the GIGA FQBN, and compare the pinned core version |
| `OUT_OF_RANGE` | resolution contract and returned representation disagree | restore the single 12-bit constant and rerun host tests before touching hardware |
| `INVALID_RESOLUTION` | lesson constant was changed outside 1–16 | restore 12; do not bypass validation with a wider shift |
| endpoints do not equal ideals | ordinary rail/reference/input error or wiring resistance, not necessarily failure | preserve the raw log; the next calibration work compares A0 with a meter |

If a meter is used, follow the
[instrument grounding checklist](../../docs/stage-2-hardware.md#using-a-meter-or-oscilloscope-safely).
Do not move wiring on a powered breadboard to make the displayed number look
right.

## Exercises

1. **Range proof:** derive 4095 from the bit count without looking at the table,
   then identify which test would fail if the validator accepted 4096.
2. **Resolution change:** predict the valid range at 10 bits. Change only
   `ADC_RESOLUTION_BITS` to 10, add 1023/1024 host cases, run the tests, then
   compile and observe. Restore 12 bits afterward.
3. **Signed fault:** add a host case for `-2`. Decide whether every negative
   result should remain `READ_ERROR`; defend the current policy before changing
   it.
4. **Status fault injection:** temporarily pass 11 to `validateAdcSample()`
   while leaving the ADC configured at 12 bits. Predict when `OUT_OF_RANGE`
   appears, observe it, and restore the shared constant.
5. **Quantization trace:** turn the knob by the smallest motion you can control
   and collect 25 triggered samples. Mark repeated codes and one-code changes;
   do not add a timer or filter.
6. **Warm-up ownership:** comment out only the warm-up read and its report.
   Explain which numbered read now owns one-time core construction and why raw
   values alone cannot measure that cost. Restore the warm-up.
7. **Electrical fault:** with power off, disconnect only the wiper-to-resistor
   jumper. Predict why A0 is then undefined rather than guaranteed zero, power
   on and take a few samples, then power off and restore the circuit.

## Completion gate

Before advancing, you can:

- draw the 3V3–potentiometer–GND circuit and the protected wiper-to-A0 path;
- derive the 0–4095 code range and explain quantization without calling it
  accuracy;
- explain why the signed `-1` check must precede an unsigned conversion;
- show a saved low/middle/high raw-code log with sequence and status fields;
- distinguish the unnumbered warm-up from requested evidence;
- name one electrical and one software explanation for an unexpected code;
- implement, predict, run, and restore one exercise change;
- state honestly why this sketch has not measured volts or sampling cadence.

Next: [Lesson 09 — Quantization and finite-batch statistics](../09_quantization_statistics/README.md).

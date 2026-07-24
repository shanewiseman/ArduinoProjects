# Validation record

This file separates what was checked by compilation from what still requires
physical observation. A successful build proves type checking, API presence,
pin symbols, preprocessing, and linking. It does not prove electrical behavior,
USB upload, timing on a live board, or the learner's understanding.

The implemented course boundary is Stage 3, Lesson 18. This record covers the
software artifacts for Stages 0–3 and explicitly lists their pending physical
evidence. Stages 4–11 have no implementation or validation claims; only their
[future scope](future-stages-4-11-scope.md) is retained.

## 2026-07-22 — compile and native-policy validation

Environment:

```text
Arduino CLI:           1.5.0 (commit dd407d42d)
Board package:         arduino:mbed_giga 4.6.0
FQBN:                  arduino:mbed_giga:giga
Target:                default M7 build selected by the FQBN
Compiler-reported max: 1,966,080 B program; 523,624 B global/dynamic budget
Compiler warnings:     all
```

The downloaded Arduino CLI Linux archive matched Arduino's published SHA-256:

```text
f4e49fb6f5d6a043f7df792ef057143c542140508081aaa52d214a9ab33141c8
```

Command path exercised:

```sh
make -C "Giga R1/Learning" verify
```

Results:

| Sketch | Program storage | Reported global data | Result |
|---|---:|---:|---|
| `00_board_checkout` | 111,080 B (5%) | 47,496 B (9%) | pass |
| `01_timing_without_blocking` | 111,360 B (5%) | 47,520 B (9%) | pass |
| `02_serial_command_console` | 111,784 B (5%) | 47,512 B (9%) | pass |
| `03_raw_button_observer` | 111,360 B (5%) | 47,512 B (9%) | pass |
| `04_debounced_button` | 111,360 B (5%) | 47,512 B (9%) | pass |
| `05_traffic_light_fsm` | 112,768 B (5%) | 47,544 B (9%) | pass |
| `06_press_duration_events` | 112,560 B (5%) | 47,536 B (9%) | pass |
| `07_measured_loop_budget` | 114,936 B (5%) | 47,616 B (9%) | pass |
| `08_adc_observer` | 118,248 B (6%) | 47,632 B (9%) | pass |
| `09_quantization_statistics` | 122,288 B (6%) | 47,680 B (9%) | pass |
| `10_periodic_analog_sampling` | 119,616 B (6%) | 47,656 B (9%) | pass |
| `11_two_point_calibration` | 120,032 B (6%) | 47,648 B (9%) | pass |
| `12_stateful_filtering` | 122,856 B (6%) | 47,712 B (9%) | pass |
| `13_pwm_is_switched_time` | 121,808 B (6%) | 47,896 B (9%) | pass |
| `14_true_dac_output` | 122,112 B (6%) | 47,912 B (9%) | pass |
| `15_calibrated_signal_console` | 134,240 B (6%) | 48,176 B (9%) | pass |
| `16_reusable_signal_core` | 122,416 B (6%) | 47,736 B (9%) | pass |
| `17_fake_driven_application` | 117,152 B (5%) | 47,768 B (9%) | pass |
| `18_layered_signal_firmware` | 134,600 B (6%) | 48,256 B (9%) | pass |

Much of the baseline footprint comes from the Arduino/Mbed core linked into even
small sketches. These figures are not the size of only the visible global
variables in each `.ino` file. Proposed Stage 6 would make that boundary
explicit with a linker-map lesson.

Native policy tests used `g++ 13.3.0`, C++14, `-Wall -Wextra -Wpedantic`, and
`-Werror`:

| Test executable | Covered evidence | Result |
|---|---|---|
| debounce tests | clean edges, bounce, glitch rejection, pending-reset cancellation, exact boundary, zero interval, press/release rollover | pass |
| traffic controller tests | nominal cycle, warning/stopped busy deadlines, metadata preservation, late steps, both timed-state rollovers, fault precedence/latch, RGB intent, debounce-to-controller timing boundary | pass |
| press-duration tests | initialization/boot suppression, exact threshold, complete edge-sequence/fault policy, counters, rollovers, RGB intent, asymmetric debounce-delivery trace | pass |
| service-budget tests | first sample, exact/over gap/work/lateness budgets, independent misses, maxima, window continuity, counter and timestamp rollovers | pass |
| Lesson 07 integration tests | production gesture routing, status-only long press, raw-to-debounced composition, short request exactly at and just after a traffic deadline | pass |
| ADC-boundary tests | signed failures, 1–16-bit resolution bounds, endpoints, out-of-range returns, stable diagnostic names | pass |
| quantization/statistics tests | bounded batches, mean/population variance, extrema, reset/fault behavior, overflow bounds, corrupt state/fault/aggregate relationships | pass |
| sample-schedule tests | invalid/max periods, exact/late/newest-slot decisions, sequential phase, cumulative misses, rollover overload, corrupt enum/pairing normalization and latch | pass |
| calibration/provenance tests | validation precedence, endpoints/interior, rounding, clamps, maximum intermediates, monotonicity, nominal/measured/invalid provenance gates | pass |
| one-pole-filter tests | coefficient bounds, initialization, known response, invalid input, reset, counter wrap, corrupt state/fault/numeric invariants and latch | pass |
| PWM output tests | overflow-safe mapping, all 256 protocol bytes, pure commit/reject/fault transitions, relational corruption, saturating counters and first-fault latch | pass |
| DAC output tests | unchanged mapper/controller policy, all 256 extended protocol bytes, defined-zero fault action, relational corruption and saturating counters | pass |
| signal-pipeline tests | ADC-range/calibration/filter configuration, calibration/filter/normalization/output composition, hold versus zero, reset, counter/output/filter relationships, corrupt enums and latch | pass |
| reusable-core relink tests | Lesson 15's production pipeline assertions compiled against extracted `GigaSignalCore` sources | pass |
| signal-application tests | effect-free construction, exact fake-port call order/counts, waiting/due/late paths, hold without output call, invalid configuration, fault zero/latch, reset scope, result-presence flags | pass |

`check-lesson-copies` also confirmed that every intentional lesson-local
snapshot is byte-for-byte identical to its tested canonical source:

- Stage 1 debouncer, traffic-controller, and press-duration policies;
- Lesson 08 ADC validation in Lessons 09–12, 14, and 15;
- Lesson 10 schedule in Lessons 12 and 15;
- Lesson 11 calibration math and Lesson 12 filter in Lesson 15;
- Lesson 13 normalized-output mapping in Lessons 14 and 15; and
- Lesson 13 output-controller policy in Lesson 14.

A separate `check-stage3-core-extraction` also confirmed every extracted
`GigaSignalCore` policy header/source is byte-for-byte identical to Lesson
15's production version. This constrains Stage 3's first step to a dependency
and link-boundary change rather than an algorithm rewrite.
`check-stage3-dependencies` scanned both library source trees and found no
Arduino include or `analogRead()`, `analogWrite()`, `micros()`, or
`Serial` statement; those effects remain in lesson composition roots.

A supplemental aggregate host run enabled AddressSanitizer and
UndefinedBehaviorSanitizer; all fifteen executables passed. Leak detection was
disabled because it is unavailable under the execution environment's tracing
wrapper, so this is not recorded as a leak check (the tested policy code also
performs no dynamic allocation).

## 2026-07-22 — Stage 3 course-boundary audit

The final course audit reran the complete `make verify` path with Arduino CLI
1.5.0, `arduino:mbed_giga` 4.6.0, warnings enabled, and the course-local
libraries. All fifteen strict native executables and all nineteen sketches
passed again. The sanitizer aggregate also passed again with leak detection
explicitly disabled as described above.

Repository-structure and documentation checks found:

- exactly 19 lesson directories, numbered 00–18, each with a same-named `.ino`
  file and README;
- no lesson or implementation artifact numbered 19 or higher;
- a main question, prediction, architecture view, exercises, and completion
  gate in every lesson guide;
- byte-identical prerequisite snapshots and Stage 3 core extraction;
- no Arduino effect in either reusable Stage 3 library;
- 104 resolving local Markdown links across 36 source Markdown files; and
- no conflict markers, trailing whitespace, or contradictory claim that a
  Stage 4–11 implementation exists.

This audit establishes the requested **software/course-authoring boundary**.
It cannot establish the learner's understanding or any electrical, timing, or
waveform result on a physical GIGA; those remain the labs below.

## Hardware validation still pending

Run these on the physical board and record actual observations:

| Check | Expected evidence | Actual evidence |
|---|---|---|
| Lesson 00 upload | uploader reports success and board restarts | _not yet recorded_ |
| Lesson 00 RGB | red, green, blue with a dark gap, repeating | _not yet recorded_ |
| Lesson 00 serial | repeating `LED: red/green/blue` at 115200 baud | _not yet recorded_ |
| Lesson 01 responsiveness | phase reports plus nonzero loop-pass report | _not yet recorded_ |
| Lesson 02 commands | `r/g/b/w/o` change output, `s/?` report, `x` is rejected | _not yet recorded_ |
| Lesson 03 input | released starts HIGH; presses produce timestamped raw edges | _not yet recorded_ |
| Lesson 04 debounce | recorded actions satisfying the selected assumption yield one Pressed and one Released event | _not yet recorded_ |
| Lesson 05 FSM | accepted green→yellow→red→green cycle; busy press increments ignored | _not yet recorded_ |
| Lesson 06 gestures | short/long classify on accepted release; boot-held input arms without a phantom gesture | _not yet recorded_ |
| Lesson 07 idle budget | one 30 s timing result with actual gap/work/lateness maxima and misses | _not yet recorded_ |
| Lesson 07 functional budget | accepted/busy short presses plus long status request in a declared window | _not yet recorded_ |
| Lesson 07 observer effect | comparable idle runs with declared periodic-report loads | _not yet recorded_ |
| Lesson 07 injected stall | temporary 20 ms stall produces a visible gap miss; restored build returns to normal | _not yet recorded_ |
| Lesson 08 ADC boundary | saved low/middle/high A0 codes, signed status, warm-up separation, circuit context | _not yet recorded_ |
| Lesson 09 finite batches | repeated held-input 256-sample summaries with mean, extrema, spread, first-rejection diagnostics if any | _not yet recorded_ |
| Lesson 10 periodic stream | 30 s timing CSV plus named-stall run, service maxima/lateness/missed slots, restored rerun | _not yet recorded_ |
| Lesson 11 calibration | two separated DMM/batch-mean fit points, at least three held-out points, provenance and residuals | _not yet recorded_ |
| Lesson 12 filtering | steady-input spread comparison and measured step response in sample count and wall time | _not yet recorded_ |
| Lesson 13 PWM | captured 25/50/75% period, frequency, HIGH/LOW time, duty, setup and uncertainty | _not yet recorded_ |
| Lesson 14 true DAC | DMM/scope 25/50/75% levels and shape compared with PWM; endpoint limits; optional loopback separately labeled | _not yet recorded_ |
| Lesson 15 integrated console | low/middle/high dual-output evidence, verbose/reduced observer windows, bad byte, reset, named fault/zero override | _not yet recorded_ |
| Lesson 16 shared core | A0 low/middle/high command transcript, reset/state counters, explicit confirmation that no output adapter/pin was used | _not yet recorded_ |
| Lesson 17 fake application | deterministic trace reconciled with predicted clock/sensor/output call counts and labeled synthetic evidence | _not yet recorded_ |
| Lesson 18 layered firmware | normal/error/reset/fault traces, verbose/reduced timing comparison, separate PWM/DAC measurements, sensor-adapter substitution | _not yet recorded_ |
| Recovery | double RESET enters recoverable upload state | _not yet recorded_ |

When recording results, include the board-package version and do not replace an
unexpected observation with the expected one. A mismatch is data for the next
diagnostic step.

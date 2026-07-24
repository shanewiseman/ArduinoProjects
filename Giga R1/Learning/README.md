# Arduino GIGA R1 WiFi learning track

This is a course in embedded-system architecture that happens to use the GIGA
R1 WiFi as its laboratory. The goal is not to accumulate sketches that work by
accident. The goal is to be able to predict, explain, change, test, and scale
each design.

The primary path uses C++ with the Arduino API and Arduino's Mbed-based GIGA
core. The implemented curriculum concludes at Stage 3 after establishing a
layered, host-tested architecture. Later study of Mbed OS, RTOS primitives,
DMA, networking, memory regions, and the dual-core architecture is preserved as
[future scope](docs/future-stages-4-11-scope.md), not implemented courseware.

## Start here

1. Read [toolchain and recovery setup](docs/setup.md).
2. Skim the [board capability map](docs/capability-map.md). Do not try to
   memorize it.
3. Read the [learning contract](docs/learning-contract.md); it explains what
   every lesson must make visible.
4. Work through the lessons in order, beginning with
   [00 — Board checkout](lessons/00_board_checkout/README.md).
5. Copy the [lab-note template](docs/lab-note-template.md) and record your
   prediction before each run.
6. Use the [roadmap](docs/roadmap.md) to see where each concept leads.

For future AI-assisted additions, start from the
[transparent implementation request template](docs/implementation-request-template.md).
It asks for ownership, timing, failure behavior, evidence, and incremental diffs
before a large implementation can become opaque.

For every lesson, use this loop:

```text
predict -> build -> observe -> explain -> modify -> measure
```

Reading code is only one part of the work. Make at least one exercise change,
and write down what you expected before uploading it.

## Implemented progression

### Stage 0 — board-only foundations

These lessons need no breadboard or external components:

| Lesson | New idea | Deliberate limitation |
|---|---|---|
| [00 — Board checkout](lessons/00_board_checkout/README.md) | `setup()`, `loop()`, GPIO, USB serial, active-low RGB LED | Uses `delay()`, so the CPU cannot react while waiting |
| [01 — Timing without blocking](lessons/01_timing_without_blocking/README.md) | elapsed-time checks, explicit state, cooperative tasks | Tasks are still hand-scheduled and share one loop |
| [02 — Serial command console](lessons/02_serial_command_console/README.md) | input/application/output layers, events, state ownership | The command protocol is intentionally one byte at a time |

The progression is intentional. Lesson 00 first makes blocking visible; Lesson
01 removes it; Lesson 02 uses the responsiveness that change created.

### Stage 1 — raw input to tested application state

Lessons 03–07 use one normally-open button between D2 and GND. Read the
[Stage 1 hardware guide](docs/stage-1-hardware.md) before wiring it.

| Lesson | New idea | Deliberate limitation |
|---|---|---|
| [03 — Raw button observer](lessons/03_raw_button_observer/README.md) | pull-up circuit, active-low input, polling, raw edges and measurement limits | Serial observation can perturb timing and miss fast bounce |
| [04 — Debounced button](lessons/04_debounced_button/README.md) | stable/candidate state, edge events, deterministic stateful policy and native tests | A fixed 25 ms policy is a declared starting point to validate against Lesson 03 measurements |
| [05 — Traffic-light FSM](lessons/05_traffic_light_fsm/README.md) | value-state model, explicit transitions, output intent, lateness/fault policy | Busy requests are counted and ignored rather than queued |
| [06 — Press-duration events](lessons/06_press_duration_events/README.md) | pair debounced edges into tested short/long semantic events | Classification waits for release; a malformed edge stream faults instead of guessing |
| [07 — Measured loop budget](lessons/07_measured_loop_budget/README.md) | service-point requirements, measured intervals, maxima/miss evidence | A finite observed maximum is not a worst-case guarantee |

### Stage 2 — analog evidence to composed signal path

Lessons 08–15 use a protected potentiometer input, then measurement tools and
separate PWM/DAC output nodes. Read the
[Stage 2 hardware guide](docs/stage-2-hardware.md) before wiring anything.

| Lesson | New idea | Deliberate limitation |
|---|---|---|
| [08 — Triggered raw ADC observer](lessons/08_adc_observer/README.md) | signed API boundary, explicit code range, one commanded conversion | No cadence, statistics, or voltage conversion |
| [09 — Quantization and finite-batch statistics](lessons/09_quantization_statistics/README.md) | bounded batch state, mean/spread, finite evidence and corruption checks | A tight batch has no controlled inter-sample period |
| [10 — Periodic analog sampling](lessons/10_periodic_analog_sampling/README.md) | anchored deadlines, newest-due-slot overload policy, misses and lateness | Cooperative polling is not a hard real-time guarantee |
| [11 — Two-point calibration](lessons/11_two_point_calibration/README.md) | affine conversion, clamping, held-out evidence, explicit provenance gate | Two points cannot prove full-range accuracy or remove noise |
| [12 — Stateful digital filtering](lessons/12_stateful_filtering/README.md) | one-pole state, step response, sample-time versus wall-time behavior | Smoothing trades response time for reduced variation |
| [13 — PWM is switched time](lessons/13_pwm_is_switched_time/README.md) | normalized intent, pure output controller, timer waveform evidence | A DMM average cannot establish waveform shape |
| [14 — True DAC output](lessons/14_true_dac_output/README.md) | pin-dependent core dispatch, analog level evidence, optional loopback limits | Command width is not analog accuracy; DAC code zero need not be GND |
| [15 — Calibrated signal console](lessons/15_calibrated_signal_console/README.md) | transaction-like orchestration, dual output intents, hold/fault propagation | Unloaded-lab failure policy is not a general actuator safety design |

Lesson 15 composes production copies of the earlier pure policies while
keeping hardware calls in adapters. Copy checks make duplication visible;
Stage 3 extracts reusable libraries only after the dependency direction is
understood.

### Stage 3 — maintainable embedded C++

Read the [Stage 3 architecture guide](docs/stage-3-architecture.md). This stage
changes dependency structure without changing the understood signal
algorithms.

| Lesson | New idea | Deliberate limitation |
|---|---|---|
| [16 — Reusable signal core](lessons/16_reusable_signal_core/README.md) | Arduino library boundary, translation units, inward dependency, extraction parity | Uses only A0/Serial; output codes are intent, not pin effects |
| [17 — Fake-driven application](lessons/17_fake_driven_application/README.md) | narrow ports, dependency injection, static lifetime, deterministic call-order tests | All time/sensor/output evidence is synthetic |
| [18 — Layered signal firmware](lessons/18_layered_signal_firmware/README.md) | composition root, real GIGA adapters, host-tested application orchestration | Virtual dispatch is accepted pending a measured reason to optimize |

`GigaSignalCore` contains no Arduino calls. `GigaSignalApplication` orders
clock, sensor, core, and output effects through three injected references.
Lesson 18 is the only place that binds those contracts to `micros()`, A0, D3,
DAC0/A12, and Serial.

## Implementation boundary

This repository implements **four stages, numbered 0–3**, comprising Lessons
00–18. Stage 3 is the final implemented stage by design. Stages 4–11
are neither implemented nor validated; their proposed learning objectives,
dependency order, evidence gates, and hardware decision points are recorded in
[Future scope: Stages 4–11](docs/future-stages-4-11-scope.md).

Physical-board observations are intentionally separate from software evidence.
Use the [validation record](docs/validation.md) to distinguish passing builds
and host tests from measurements that still must be performed on your GIGA.

Run all hardware-independent policy tests with `make -C "Giga R1/Learning" test-host`.
The native tests do not replace hardware observation; they isolate decision
logic so failures can be located to policy or adapters.

## How the board fits together

```text
                         Arduino sketch
                   setup(), loop(), libraries
                              |
                    Arduino Mbed OS core
                              |
            +-----------------+-----------------+
            |                                   |
     Cortex-M7 (primary)                 Cortex-M4 (optional)
   application, USB, network          candidate for isolated work
            |                                   |
            +---------- STM32H747 ---------------+
              GPIO, timers, ADC/DAC, buses, DMA
                    |                 |
          onboard/external I/O   Wi-Fi/BLE module,
                                 external memories,
                                 USB/audio/camera
```

Early lessons run only on the primary M7 core. Using two cores before resource
ownership, timing, and failure behavior are understood would add complexity
without adding understanding.

## Course conventions

- All GPIO is treated as **3.3 V logic**. Mechanical Mega-style compatibility
  does not imply that a 5 V shield is electrically safe.
- Early sketches stay in one `.ino` file so the entire execution model is
  visible. Multiple files and reusable libraries are introduced when they
  solve a demonstrated problem.
- Constants have units in their names (`INTERVAL_MS`, for example).
- Long-lived behavior is represented as explicit state, not as a chain of
  delays.
- Each peripheral has one documented owner.
- Failures are bounded and observable: timeouts, counters, and status reports
  replace silent hangs where practical.
- Dynamic allocation, interrupts, threads, DMA, and the second core must each
  earn their complexity through a measured requirement.

## Repository layout

```text
Giga R1/Learning/
  docs/       board map, setup, teaching contract, and roadmap
  lessons/    small, independent sketches in dependency order
  projects/   integrated systems assembled from understood lessons
  libraries/  reusable core/application components with explicit dependencies
  tools/      reproducible support scripts when the course needs them
```

Each Arduino sketch directory has the same name as its `.ino` file, so it opens
cleanly in Arduino IDE and compiles directly with Arduino CLI.

## Authoritative references

- [Official GIGA R1 WiFi board page](https://docs.arduino.cc/hardware/giga-r1-wifi/)
- [Official board datasheet](https://docs.arduino.cc/resources/datasheets/ABX00063-datasheet.pdf)
- [Official pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)
- [ArduinoCore-mbed source](https://github.com/arduino/ArduinoCore-mbed)
- [STM32H747XI product page](https://www.st.com/en/microcontrollers-microprocessors/stm32h747xi.html)

When prose here and a current datasheet disagree, stop and resolve the
difference before wiring hardware. The datasheet and schematic are the final
authority for electrical limits.

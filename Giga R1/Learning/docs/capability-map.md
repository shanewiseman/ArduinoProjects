# GIGA R1 WiFi capability map

This map is an orientation aid and curriculum index, not a replacement for the
datasheet or pinout. It was checked against official sources on 2026-07-22.

## Processing and memory

| Resource | Board capability | Why it matters in the course |
|---|---|---|
| MCU | STM32H747XI | A high-performance microcontroller whose peripherals and memory system are substantially richer than an 8-bit Arduino |
| Primary core | Arm Cortex-M7, up to 480 MHz, caches and double-precision FPU | Runs the implemented sketches; proposed Stage 6 studies cache, performance, and nondeterminism |
| Secondary core | Arm Cortex-M4, up to 240 MHz, FPU | Enables deliberate workload isolation after single-core concurrency is understood |
| Internal memory | 2 MB flash and 1 MB RAM | Holds firmware and low-latency working state; linker and memory-budget lessons make placement visible |
| External memory | 16 MB QSPI NOR flash and 8 MB SDRAM | Enables larger assets and buffers but has different lifetime, initialization, and performance properties |

The M7 is the default target. The M4 does not simply start as a second copy of
`loop()`; it has a separate image, boot process, resource ownership problem, and
communication contract.

## I/O and communication

The ordinary Arduino API and pinout identify 12 analog inputs, A0–A11, plus two
12-bit DAC outputs. The board manual also contains a 14-analog-input summary,
so this course preserves that source ambiguity instead of silently counting the
two DAC headers as beginner ADC inputs. A8–A11 are analog-only rather than
general digital pins. The board also exposes multiple UART, I2C, and SPI
interfaces; CAN requires an external physical-layer transceiver. Exact analog
and PWM counts, alternate functions, and pin conflicts must be resolved using
the current
[official pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf).

Board-specific interfaces include:

- USB-C for power/programming and USB device operation;
- USB-A for USB host projects;
- Wi-Fi 802.11 b/g/n and Bluetooth Low Energy through the onboard Murata 1DX
  radio module;
- an onboard ATECC608A secure element;
- camera connectors and a 3.5 mm audio input/output connector;
- a common-anode onboard RGB LED; the Arduino core names its channels `LEDR`,
  `LEDG`, and `LEDB`.

The RGB LED channels are **active-low**: writing `LOW` turns a channel on and
writing `HIGH` turns it off. Lessons 00–02 use this apparent inversion to show
why software names must reflect the electrical circuit.

## Electrical model

- GPIO uses a **3.3 V logic domain**.
- Use **8 mA per GPIO** as the normal design ceiling published in Arduino's tech
  specs. The pinout's 20 mA per-pin and 140 mA total figures are absolute
  maxima, not operating targets.
- Never assume a Mega-format shield is voltage-compatible merely because it
  fits mechanically.
- A GPIO signal is for logic, not for directly powering motors, relays,
  solenoids, speakers, or other substantial loads.
- Check the datasheet and schematic for per-pin, per-port, and total current
  limits before driving any load.
- CAN pins provide controller signals, not CAN-bus voltage levels; use a proper
  transceiver and termination.
- The USB-A host port has a finite current budget (approximately 500 mA) and is
  not a board power input.
- Connect the supplied external antenna before wireless lessons; the GIGA does
  not provide a useful onboard antenna for the radio module.
- Use the conservative VIN operating range of 6–24 V. The current Arduino
  datasheet gives 6–24 V in its summary but a 32 V upper bound in its
  recommended-conditions table, which is a reason not to design near the
  disputed edge.

The first three lessons use only onboard hardware. Stages 1–2 then add a
button, protected potentiometer input, optional current-limited LED, and
measurement instruments so pull-ups, timing, ADC behavior, PWM, and DAC output
can be observed rather than hand-waved.

## Software stack

```text
your application policy
        |
Arduino API and selected libraries
        |
ArduinoCore-mbed / Mbed OS services
        |
STM32 HAL, peripheral drivers, interrupts, DMA
        |
STM32H747 hardware and board-level circuits
```

The board package FQBN is `arduino:mbed_giga:giga`; the initial pinned course
baseline is ArduinoCore-mbed 4.6.0. Arduino abstractions are a useful starting
layer, not a wall: the official core permits sketches to call Mbed APIs, and its
source is part of the material studied later.

## Capability-to-lesson index

Numbered lessons in this table are implemented. Entries named as proposed
stages point into the [future scope](future-stages-4-11-scope.md) and are not
implemented lessons.

| Capability | First studied | Deeper treatment |
|---|---|---|
| RGB LED and GPIO | Lessons 00–02 | electrical I/O, PWM, direct path through the core |
| USB serial | Lessons 00–02 | framed protocols, diagnostics, USB device roles |
| Time and timers | Lesson 01 | scheduler policy, interrupts, latency and jitter |
| Classic ADC | Lesson 08 | finite batches, periodic sampling, calibration, filtering, later DMA acquisition |
| PWM/timer output | Lesson 13 | measured timer ownership, direct Mbed control, later waveform pipelines |
| True DAC output | Lesson 14 | calibrated signal console, later buffered/DMA generation |
| Composed analog/output path | Lesson 15 | Lessons 16–18 library extraction, fake-driven application tests, and hardware composition root |
| UART/I2C/SPI | Proposed Stage 4 | testable drivers, timeouts, protocol analysis |
| Mbed RTOS | Proposed Stage 5 | queues, mutexes, priorities, watchdogs |
| SDRAM/QSPI/cache/DMA | Proposed Stage 6 | buffer ownership, bandwidth, zero-copy designs |
| Wi-Fi/BLE/secure element | Proposed Stage 7 | reconnection, versioned protocols, TLS and provisioning |
| M4 core and RPC | Proposed Stage 8 | measured partitioning and degraded operation |
| USB host/audio/camera/display | Proposed Stage 9 | bandwidth, frame/sample buffers, device lifecycles |
| CAN | Proposed Stage 10 | transceiver, termination, arbitration and recovery |

## Source notes and known software caveats

- [Official board datasheet](https://docs.arduino.cc/resources/datasheets/ABX00063-datasheet.pdf)
  is the source for the processor, memory, board-level interfaces, logic domain,
  and published I/O counts.
- [ArduinoCore-mbed GIGA variant](https://github.com/arduino/ArduinoCore-mbed/tree/main/variants/GIGA)
  is the source for Arduino pin names and software mappings. Its `pins_arduino.h`
  maps `LED_BUILTIN` to the green channel and defines `LEDR`, `LEDG`, and `LEDB`.
- [Arduino Advanced Analog](https://docs.arduino.cc/libraries/arduino_advancedanalog/)
  provides DMA-backed ADC, DAC, and I2S APIs. Library support and pin limitations
  can change independently of the underlying hardware, so a future
  implementation must pin and record a tested library version.
- [Official dual-core guide](https://docs.arduino.cc/tutorials/giga-r1-wifi/giga-dual-core/)
  covers image partitioning, booting the M4, and RPC. In the supported Arduino
  dual-core workflow at the pinned core version, the M7 is required and starts
  the M4, M4 sketches have no direct USB Serial or Wi-Fi API access, default RPC
  calls block, and the cores receive no automatic peripheral arbitration. Those
  are software-workflow claims rather than absolute limits of the STM32H747
  silicon. The mechanics are reserved for proposed Stage 8, after resource
  ownership and concurrency have been learned on one core.

Current official sources also contain differences worth preserving as lessons
in evidence: 8 mA working current versus higher absolute maxima, 12 ordinary
ADC inputs versus a 14-input manual summary, 12 versus 13 reported PWM-capable
header/channel counts, and 6–24 V versus a higher VIN maximum. This track uses
the conservative, explicit pin/API set and records the source instead of
smoothing over the disagreement.

Treat a board feature, a core mapping, and a library feature as three different
claims. Hardware may exist even when a particular library does not currently
expose it.

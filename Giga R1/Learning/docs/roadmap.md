# Progressive roadmap

> **Implementation boundary:** the course currently implements Stages 0–3
> (Lessons 00–18) and stops after Stage 3 by design. Stages 4–11 below are
> proposed scope only: no sketches, libraries, builds, or physical validation
> are claimed. See the detailed
> [future Stages 4–11 scope and handoff](future-stages-4-11-scope.md).

The roadmap is a dependency graph, not a race to advanced features.

```text
board and toolchain
        |
GPIO -> nonblocking time -> explicit state
        |                    |
analog measurement     modular architecture
        |                    |
        +---- UART / I2C / SPI drivers
                       |
          interrupts and Mbed RTOS
                       |
             memory, buffers, DMA
                  /             \
         networking          USB/media
                  \             /
                  dual-core design
                       |
            reliability and debugging
                       |
                    capstone
```

## Stages

| Stage | Status | Integrated result | Architectural question |
|---|---|---|---|
| 0. Board literacy | implemented; physical evidence pending | Board-only diagnostic | Can I build, upload, observe, and recover reproducibly? |
| 1. Digital I/O and time | implemented; physical evidence pending | Responsive traffic light/button controller | Where does state live when behavior is no longer a linear script? |
| 2. Analog and control | implemented; physical evidence pending | Calibrated signal console | How do physical uncertainty, sampling, filtering, PWM, and DAC differ? |
| 3. Maintainable C++ | implemented; physical evidence pending | Layered, host-tested firmware | Which logic truly depends on hardware? |
| 4. UART/I2C/SPI | proposed scope | Modular sensor hub | Who owns a bus, and how are framing, timeouts, and malformed data handled? |
| 5. Interrupts and RTOS | proposed scope | Deterministic pulse/sensor monitor | What must happen now, and what should be deferred? |
| 6. Memory and DMA | proposed scope | Buffered waveform recorder/generator | Who owns each buffer, and can the bandwidth budget close? |
| 7. Connectivity | proposed scope | Local-first telemetry node | How does firmware behave when the network is slow, hostile, or absent? |
| 8. Dual core | proposed scope | Split acquisition and supervisory system | Does the second core provide a measured benefit with clear ownership? |
| 9. Rich I/O electives | proposed scope | USB/audio/display/camera branch | What do large, continuous data flows do to memory and latency? |
| 10. Reliability and CAN | proposed scope | Fault-tolerant controller/instrument | Can the system diagnose, contain, and recover from faults? |
| 11. Capstone | proposed scope | Networked condition-monitoring appliance | Can the full design be defended with requirements and measurements? |

## Stage 0 — board literacy (software implementation complete; physical evidence pending)

- [x] Board capability and electrical-orientation map
- [x] Lesson 00: blocking RGB/serial board checkout
- [x] Lesson 01: elapsed-time scheduling and explicit color state
- [x] Lesson 02: layered serial command console
- [ ] Record toolchain versions and a golden hardware transcript
- [x] Add an automated compile target and verify all three Stage 0 sketches against the
  pinned core; see [validation record](validation.md)

Gate: compile, upload, observe the expected RGB/serial behavior, distinguish a
compile failure from an upload failure, and recover to a known-good sketch.

## Stage 1 — digital I/O, time, and explicit state (software implementation complete; physical evidence pending)

Lessons introduce only one major idea at a time:

- [x] safe 3.3 V pull-up/button circuit and explicit pin ownership;
- [x] Lesson 03: observe raw switch edges and measurement limits;
- [x] Lesson 04: timestamp-based debounce, edge events, and rollover tests;
- [x] Lesson 05: finite-state traffic policy, lateness, and fault behavior;
- [x] Lesson 06: release-classified short/long press-duration events;
- [x] Lesson 07: integrated controller with a measured loop-service budget;
- [ ] record raw/debounced/controller evidence from the physical board;
- [ ] record idle, functional, observer-effect, and injected-stall timing runs.

The designed sequence now reaches a controller whose semantic input pipeline,
traffic policy, output ownership, and cooperative service budget are all
explicit and host-tested. Physical runs remain the evidence gate before analog
hardware is added.

Gate: no blocking delay in the restored/default normal path (the named fault
injection is excluded), one event per accepted stable transition under declared
sampled-signal assumptions, passing simulated
rollover tests, and a recorded normal workload that meets its declared service,
work-duration, and transition-lateness budgets.

## Stage 2 — analog input, PWM, DAC, and measurement (implementation complete; physical evidence pending)

- [x] conservative 3.3 V analog/output wiring and instrument guide;
- [x] Lesson 08: one triggered ADC conversion and signed validation boundary;
- [x] Lesson 09: bounded finite batches, quantization statistics, and corrupt-model defenses;
- [x] Lesson 10: anchored periodic sampling with explicit skipped-slot policy;
- [x] Lesson 11: two-point conversion, clamping, held-out validation workflow, and provenance gate;
- [x] Lesson 12: one-pole filter state, sample-domain response, and reset/fault policy;
- [x] Lesson 13: normalized output intent and measured PWM waveform contract;
- [x] Lesson 14: true DAC dispatch, unloaded level evidence, and optional loopback limits;
- [x] Lesson 15: scheduled ADC-to-filter-to-PWM/DAC orchestration with explicit hold/fault actions;
- [x] strict native tests, prerequisite-copy checks, and pinned-core builds;
- [ ] record low/middle/high ADC batches and two-point plus held-out DMM evidence;
- [ ] record periodic-sampling/observer/missed-slot evidence;
- [ ] record filter steady-state and step-response evidence;
- [ ] capture PWM period/duty and true-DAC levels with instrument context; and
- [ ] run the integrated verbose/reduced-observer and fault/reset experiments.

The software architecture is implemented, but compilation and host tests are
not the physical Stage 2 gate. Complete the measurement tables in each lesson
on the actual board before treating its expected behavior as observed.

Gate: report mean, spread, calibration residuals, filter response, timing/miss
evidence, PWM waveform measurements, DAC level measurements, provenance, and
instrument uncertainty instead of claiming performance from nominal bit depth
or successful API calls alone. Trace accepted, rejected-input, and internal-
fault transactions through the integrated console and make one test-first
policy change.

## Stage 3 — maintainable embedded C++ (implementation complete; physical evidence pending)

- [x] document inward dependency direction, composition-root ownership, object
  lifetime, dispatch cost, and the extraction decision;
- [x] Lesson 16: extract Lesson 15's unchanged pure policies into
  `GigaSignalCore`, enforce byte parity, and test the new link boundary;
- [x] Lesson 17: inject a fake clock, sensor, and output into the production
  application and reconcile exact call-order/count evidence;
- [x] Lesson 18: bind that same application to explicit GIGA clock, A0, PWM,
  DAC, and presentation adapters;
- [x] strict native application tests and pinned-core builds;
- [ ] record Lesson 16 A0 intent-only transcript and prove no output adapter is
  present;
- [ ] record Lesson 17 deterministic transcript and reconcile every fake call;
- [ ] record Lesson 18 normal, ordinary-error, reset, and latched-fault traces;
- [ ] measure Lesson 18 PWM/DAC outputs and application service duration; and
- [ ] substitute a sensor adapter without modifying application/core policy.

The interfaces are limited to boundaries with two concrete implementations:
fake and hardware. Core math remains direct. Long-lived objects are statically
owned; virtual dispatch earns its place through deterministic substitution and
remains a measurable cost.

Gate: application policy runs unchanged in host tests and on the GIGA, Arduino
access is confined to the composition root's adapters, and changing a sensor
does not change control policy. Explain constructor lifetime, maximum calls per
service step, library discovery/linking, and what host tests cannot prove about
physical output.

## Proposed Stage 4 — serial buses and driver architecture

Build incremental UART framing/checksums, a small I2C register driver from a
datasheet, and an SPI transaction layer. Capture and decode real bus traffic.
Every synchronous driver documents its maximum blocking time and unplugged
behavior.

Gate: corrupted/fragmented input and missing peripherals cause bounded,
counted errors rather than hangs.

## Proposed Stage 5 — interrupts, timers, and Mbed RTOS

Compare polling, ISR-deferred work, cooperative tasks, and threads. Study
`volatile` versus atomic synchronization, queues, priorities, stack budgets,
backpressure, watchdogs, races, and deadlocks.

Gate: task/ISR ownership is documented and latency/jitter plus queue high-water
marks are measured under stress.

## Proposed Stage 6 — memory, buffering, and DMA

Map static, stack, heap, internal RAM, SDRAM, and QSPI roles. Build ring buffers
and producer/consumer pipelines, then inspect the DMA-backed
Arduino_AdvancedAnalog buffer lifecycle.

Gate: sustain a declared sample rate with a closed byte-rate/memory budget and
visible overflow/underrun counters.

## Proposed Stage 7 — connectivity and distributed behavior

Progress from Wi-Fi scanning through DHCP/DNS/NTP and local TCP/UDP/HTTP to a
versioned telemetry protocol. Add a reconnection state machine, exponential
backoff, offline buffering, BLE configuration, TLS, and credential handling.

Gate: network and server loss do not stop sensing, exhaust memory, or require a
manual reboot.

## Proposed Stage 8 — dual-core architecture and RPC

Only now add the M4 image, boot sequence, per-core diagnostics, resource
ownership matrix, RPC contracts, batching, versioning, timeouts, and degraded
mode. A likely split is deterministic acquisition/control on M4 and networking,
UI, and orchestration on M7.

Gate: measure RPC latency/throughput and sampling jitter; use two cores only if
the data shows a benefit or there is a clear isolation requirement.

## Proposed Stages 9–10 — electives and production behavior

Select USB host/device, audio, display/camera, and CAN branches according to
available hardware. Add JTAG/source debugging, assertions, reset-cause reports,
watchdog, RTC, persistent configuration with CRC/versioning, power-cycle tests,
fault injection, and soak tests.

## Proposed Stage 11 — capstone

Recommended capstone: a networked condition-monitoring/data-acquisition
appliance. Required artifacts include measurable requirements, system and
component diagrams, pin/bus ownership, CPU/memory/bandwidth/latency budgets,
versioned protocols, host and hardware tests, fault injection, an extended soak,
and an architectural retrospective.

The capstone should make timing, queue depth, dropped data, communication
failures, reset reason, and firmware versions observable. “It usually works” is
not an acceptance criterion.

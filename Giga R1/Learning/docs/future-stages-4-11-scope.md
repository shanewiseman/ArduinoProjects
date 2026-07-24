# Future scope: Stages 4–11

## Status and purpose

The implemented course ends after **Stage 3, Lesson 18**. Stages 4–11 in this
document are a future curriculum and architecture handoff only. They contain no
implemented sketches, libraries, passing builds, measured timing, captured bus
traffic, or physical-board validation. A future implementation must not cite
this document as evidence that any proposed behavior works.

The purpose of preserving the remaining scope is to show how the foundations
from Stages 0–3 can grow without turning later examples into opaque feature
demos. Each stage has a reason to exist, an ordered progression, explicit
failure work, and an evidence gate. The detailed lesson count and component
choices remain adjustable when the learner's hardware and measurements are
known.

```text
implemented now                              future scope only

Stages 0–3                                   Stages 4–11
GPIO/time/state -> analog -> layering   ->   buses -> concurrency -> DMA
                                                   -> networking -> dual core
                                                   -> rich I/O -> reliability
                                                   -> capstone
```

## Rules that carry into every future stage

Every future lesson must follow the [learning contract](learning-contract.md):

1. introduce one primary source of complexity and state the prerequisite;
2. ask for a prediction before presenting observed evidence;
3. expose control flow, data flow, state, resource ownership, and lifetime;
4. identify every call that can block, allocate, copy, touch hardware, or cross
   an interrupt, DMA, task, network, or core boundary;
5. declare timing, memory, bandwidth, queue, and retry budgets where relevant;
6. keep pure policy host-testable and bind hardware in a visible composition
   root when that separation is useful;
7. make absent, late, malformed, excessive, and contradictory input observable
   through bounded behavior and counters;
8. separate host-test, compile, and physical-board evidence;
9. include a guided change and fault injection rather than only a finished
   implementation; and
10. pin the Arduino CLI, GIGA core, library versions, wiring, and measurement
    setup used to produce evidence.

Using a library is permitted, but its public API is not a sufficient
explanation. The lesson must trace at least one relevant path into its source
and document its ownership, allocation, timing, and error contracts. New work
should begin with the [implementation request template](implementation-request-template.md).

## Dependency order

| Stage | Proposed integrated result | Depends on | Complexity it earns |
|---|---|---|---|
| 4 | modular UART/I2C/SPI sensor hub | Stage 3 ports and composition root | byte/register/transaction boundaries |
| 5 | deterministic pulse and sensor monitor | Stage 4 bounded drivers | ISR deferral, queues, tasks, and scheduling |
| 6 | buffered waveform recorder/generator | Stage 5 ownership and backpressure | memory regions, buffering, cache, and DMA |
| 7 | local-first telemetry node | Stage 6 bounded data pipeline | unreliable networks and distributed state |
| 8 | split acquisition/supervisory system | Stages 5–7 measurements | cross-core ownership and RPC |
| 9 | one rich-I/O elective | Stage 6 resource budgets | sustained USB/audio/video/display data flow |
| 10 | fault-tolerant controller/instrument | Stages 4–9 failure models | recovery, persistence, debugging, and CAN |
| 11 | networked condition monitor | all selected prior stages | requirements-driven system integration |

The order is intentional. A stage may be skipped when its mechanism is not
needed, but later work must not assume an ownership, timing, or failure contract
that was never established and measured.

## Non-goals of this handoff

- It does not prescribe exact lesson numbers or promise a particular peripheral
  library will remain compatible.
- It does not require using every GIGA feature or both cores in the capstone.
- It is not a bill of materials, wiring authority, API guarantee, or substitute
  for the current board, breakout, and component datasheets.
- It does not turn expected results into measured results or satisfy any future
  stage's completion gate.
- It does not authorize a future implementation to replace the transparent,
  incremental architecture established in Stages 0–3 with a black-box stack.

## Stage 4 — UART, I2C, SPI, and driver architecture

### Learning objective

Move the Stage 3 sensor port from a single synchronous ADC call to explicit
communication protocols. The learner should be able to distinguish a byte
stream, addressed register bus, and clocked transaction; explain who owns each
bus; and locate framing, protocol, transport, and device errors separately.

### Proposed progression

1. Build and host-test a fixed-size binary frame parser before touching UART:
   synchronization, length, payload, checksum/CRC, incremental fragments,
   resynchronization, timeout input, and saturating error counters.
2. Exercise a physical UART loopback or second 3.3 V device with fragmented,
   corrupt, late, and over-rate frames. Compare protocol timeouts with the
   serial driver's own blocking behavior.
3. Read an I2C device datasheet, implement the smallest explicit register
   transaction, validate identity registers where available, and separate NACK,
   short read, invalid value, stale value, and bus-stall outcomes.
4. Add an SPI transaction layer with visible chip-select ownership, mode, bit
   order, clock rate, transfer length, and full-duplex semantics. Capture the
   transaction and decode it against the datasheet.
5. Compose selected adapters behind the Stage 3 `SignalSensorPort` or a new
   narrow hub interface without changing the already-tested signal policy.

A simple temperature sensor such as the MCP9808 is a possible I2C teaching
device, not a committed dependency. Selection must be confirmed from the
[manufacturer datasheet](https://ww1.microchip.com/downloads/en/DeviceDoc/MCP9808-0.5C-Maximum-Accuracy-Digital-Temperature-Sensor-Data-Sheet-DS20005095B.pdf),
the exact breakout schematic, and 3.3 V-safe wiring. The SPI device should be
chosen only after deciding whether the lesson needs a register peripheral,
storage, or a sampled data source.

### Required artifacts and evidence

- protocol grammar and state diagram;
- pin/bus/adapter ownership table based on the current
  [GIGA datasheet](https://docs.arduino.cc/resources/datasheets/ABX00063-datasheet.pdf)
  and pinned core's actual variant definitions;
- blocking-time analysis of the exact UART, `Wire`, and SPI calls in use;
- host tests for every parser boundary and malformed input class;
- logic-analyzer or oscilloscope captures tied to decoded transactions;
- unplugged, wrong-address/chip-select, fragmented, corrupt, and excessive-rate
  runs with observable counters; and
- an explicit conclusion about whether a hard timeout is actually enforceable
  through the selected core API. If it is not, the lesson must say so and
  constrain the architecture instead of inventing a guarantee.

Gate: missing peripherals and corrupt or fragmented traffic produce bounded,
counted outcomes rather than a silent hang, and replacing one sensor adapter
does not modify application policy.

## Stage 5 — interrupts, timers, and Mbed RTOS

### Learning objective

Choose between polling, an interrupt, a cooperative task, and a thread from a
measured requirement. Understand that an ISR changes concurrency and ownership,
not merely response speed.

### Proposed progression

1. Measure a polling baseline for pulse capture and sensor service.
2. Add a minimal ISR that records only fixed-size event data or a counter;
   defer parsing, logging, and device access to normal context.
3. Compare `volatile` visibility with atomicity and critical sections using a
   deliberately torn or lost-update example.
4. Introduce a fixed-capacity single-producer/single-consumer queue with drop
   policy, depth, high-water mark, and overflow tests.
5. Rebuild the same workload with Mbed threads/timers, documenting priorities,
   stack sizes, wakeups, blocking calls, and peripheral ownership.
6. Add watchdog reasoning, injected stalls, priority inversion/race exercises,
   and a recovery path.

Required evidence includes polling-versus-interrupt latency and jitter,
worst-observed ISR duration, queue occupancy under stress, drops, task stack
headroom, missed deadlines, and a trace showing that deferred work never runs
inside the ISR.

Gate: every shared object and ISR/task transition has one documented
synchronization rule; stress runs meet a declared latency budget or expose a
counted miss without deadlock or silent corruption.

## Stage 6 — memory, buffering, cache, and DMA

### Learning objective

Treat memory and movement of data as designed resources. Explain where every
buffer lives, who may access it, when ownership transfers, and why DMA/cache
coherency can invalidate an otherwise plausible program.

### Proposed progression

1. Read the build report and linker map; classify static storage, stack, heap,
   internal RAM, external SDRAM, flash/QSPI, and memory-mapped resources.
2. Implement and host-test a fixed-capacity ring buffer, including wrap,
   full/empty distinction, overflow policy, and counters.
3. Close a sample-rate budget: bytes per sample, producer rate, consumer
   service rate, burst duration, buffer depth, copy count, and storage/network
   drain rate.
4. Build a buffered recorder without DMA and measure CPU/service behavior.
5. Inspect and then use the pinned Arduino_AdvancedAnalog DMA-buffer lifecycle,
   including allocation/ownership, completion notification, reuse, alignment,
   and cache maintenance requirements.
6. Inject a slow consumer, withheld buffer return, overflow, underrun, and
   invalid-state transition.

Gate: the recorder/generator sustains a declared rate for a declared duration
with a closed byte-rate and memory budget. Overflow/underrun is either absent
under the acceptance workload or intentionally triggered, counted, and
recovered according to policy.

## Stage 7 — connectivity and distributed behavior

### Learning objective

Preserve sensing and bounded memory when Wi-Fi, name resolution, time, a server,
or TLS is unavailable. Model connectivity as a state machine rather than a
blocking prerequisite for the application.

### Proposed progression

1. Inventory the exact radio firmware/library versions and scan locally.
2. Separate link, address acquisition, DNS, time synchronization, transport,
   application protocol, and server acknowledgement states.
3. Send a small versioned telemetry message over a local UDP or TCP endpoint;
   define byte order, sequence, timestamp provenance, schema version, and
   duplicate/loss behavior.
4. Add bounded connect/request deadlines, exponential backoff with jitter,
   retry ceilings, and observability per failure layer.
5. Add a fixed-capacity offline queue with an explicit oldest/newest drop policy
   while acquisition continues.
6. Introduce HTTP or MQTT only after tracing the selected library's buffering
   and blocking behavior. Then add TLS trust, certificate time dependency,
   credential provisioning/redaction, and rotation policy.
7. Treat BLE provisioning as an optional configuration boundary, not a place
   to hard-code production secrets.

Gate: disconnect the access point and server independently, break DNS/time,
slow acknowledgements, and reboot each endpoint. Sensing continues; memory and
retry rates remain bounded; reconnection needs no board power cycle; and logs
do not reveal credentials.

## Stage 8 — dual-core architecture and RPC

### Learning objective

Add the Cortex-M4 only for a measured throughput/latency benefit or a clear
isolation requirement. Make resource ownership and failure across two firmware
images explicit.

### Proposed progression

1. Retain the single-core system as the measured baseline.
2. Build the smallest M4 image and record both cores' boot order, firmware
   identity, heartbeats, and independent diagnostics.
3. Create a resource matrix assigning every pin, peripheral, interrupt, memory
   region, buffer, and recovery action to exactly one core.
4. Define versioned, fixed-size RPC messages with request identity, bounded
   payload, timeout, cancellation/late-reply behavior, and compatibility rules.
5. Measure per-message overhead, then batch data deliberately and measure the
   latency/throughput tradeoff.
6. Stop, delay, corrupt, or version-mismatch one side and demonstrate a bounded
   degraded mode and restart handshake.

A candidate split is acquisition/control on M4 and networking/presentation on
M7, but measurements may reject it. No peripheral may be casually driven by
both cores.

Gate: compare single- and dual-core sampling jitter, CPU use, and end-to-end
latency; record RPC throughput and timeout behavior; and defend the split with
data or return to the simpler single-core architecture.

## Stage 9 — rich-I/O elective

### Learning objective

Choose **one** branch based on available hardware and an architectural question,
then apply the Stage 6 ownership and bandwidth discipline to a sustained data
flow. Possible branches are USB host/device, audio input/output, display/touch,
or camera capture.

All branches must expose enumeration/initialization state, buffer lifecycle,
format negotiation, throughput and frame/sample deadlines, disconnection, and
recovery. The lesson must calculate memory occupied by in-flight data and show
which processing can be dropped, reduced, or deferred during overload.

Gate: the selected path runs for a declared duration with measured throughput,
latency, memory, and drop/underrun evidence, then survives disconnect or source
loss without leaking resources or blocking unrelated control work.

## Stage 10 — reliability, debugging, persistence, and CAN

### Learning objective

Turn failure behavior into a designed system property. CAN is included only
with the required external 3.3 V-compatible transceiver, termination, and safe
test network; the microcontroller's controller pins are not a complete CAN
physical layer.

### Proposed progression

1. Add assertions/fault records, reset-cause reporting, firmware/build identity,
   heartbeats, and a watchdog whose owner and feed conditions are justified.
2. Store a versioned fixed-size configuration with length, CRC, range checks,
   migration/default policy, and interruption-safe update strategy.
3. Perform repeatable cold/warm reset and power-interruption tests, including a
   corrupt or old configuration image.
4. Use source-level debugging/JTAG where available to trace one real fault
   without changing timing through excessive logging.
5. For the CAN branch, define message identifiers, units, ranges, cadence,
   freshness, bus-load budget, acknowledgement/retry/error-state behavior, and
   transceiver/termination ownership.
6. Run fault injection and an extended soak while recording maximum queue
   depth, missed deadlines, communication errors, resets, and first-fault data.

Gate: the system detects, contains, records, and—where declared safe—recovers
from task stalls, corrupt configuration, communication loss, and power cycles.
The CAN branch additionally needs physical-layer captures and controlled
disconnect/termination/error experiments.

## Stage 11 — requirements-driven capstone

### Proposed system

Build a networked condition-monitoring/data-acquisition appliance from only
the branches actually completed and measured. The capstone is not permission
to hide integration in a framework; it is a demonstration that the learner can
defend the architecture and change it deliberately.

Required artifacts:

- measurable functional and failure requirements plus explicit non-goals;
- context, component, data-flow, state, deployment, and recovery diagrams;
- pin, bus, core, task, interrupt, DMA, buffer, and persistent-data ownership;
- CPU, stack, memory, byte-rate, storage, network, power, latency, jitter, queue,
  and retry budgets with units and margins;
- versioned sensor, RPC, telemetry, and stored-configuration schemas;
- host unit/integration tests, pinned builds, hardware tests, captures, fault
  injection, power-cycle tests, and a declared-duration soak;
- observable firmware versions, reset reasons, health, queue depth, drops,
  misses, timeouts, first fault, and data provenance; and
- an architectural retrospective that identifies what should remain, what
  failed to earn its complexity, and the next smallest justified change.

Gate: trace at least one normal and every named failure path from physical
input to stored/transmitted output, reproduce the acceptance evidence, explain
all resource ownership, and modify one requirement without replacing the
system wholesale.

## Hardware acquisition decision points

Do not buy the entire future bill of materials up front. Acquire hardware only
when its stage is selected and its electrical/protocol documentation is
available.

| Before stage | Decide and verify |
|---|---|
| 4 | 3.3 V UART peer/loopback, documented I2C sensor breakout, selected SPI device, logic analyzer bandwidth, exact pin mapping |
| 5 | pulse source or signal generator, safe voltage levels, oscilloscope/logic analyzer timing resolution |
| 6 | desired sample rate/storage duration, whether external SDRAM/storage is actually needed |
| 7 | local test server, isolated/reconfigurable Wi-Fi environment, credential and certificate workflow |
| 8 | whether Stage 7 measurements justify M4 complexity; no additional board is inherently required |
| 9 | exactly one supported USB/audio/display/camera branch and its power/bandwidth needs |
| 10 | debugger if selected; CAN transceiver, two terminated nodes, and safe fault-injection setup if CAN is selected |
| 11 | sensors, enclosure, power supply, and instruments implied by written capstone requirements |

For every purchase, verify the device datasheet, the breakout's schematic and
level shifting, supply current, logic voltage, connector pinout, and whether a
maintained library supports the pinned GIGA core. “Arduino compatible” is not
an electrical specification.

## Future implementation checklist

Before calling any future stage implemented:

- [ ] convert that stage's scope into numbered, one-concept lessons;
- [ ] record chosen hardware and unresolved datasheet/core facts;
- [ ] create diagrams, ownership tables, and quantitative budgets before code;
- [ ] implement the smallest mechanism and show incremental diffs;
- [ ] test pure boundaries and all named malformed/failure cases on the host;
- [ ] compile every sketch against the pinned GIGA toolchain;
- [ ] capture the required physical evidence on the actual board;
- [ ] preserve expected versus actual results and diagnose mismatches;
- [ ] complete a learner explanation, guided modification, and fault exercise;
  and
- [ ] update [validation.md](validation.md) with commands, versions, results,
  limitations, and links to raw evidence.

Until those boxes are satisfied for a stage, label it **proposed**, not
implemented. The [roadmap](roadmap.md) remains the concise dependency view;
this file is the scope boundary and handoff for any work after Stage 3.

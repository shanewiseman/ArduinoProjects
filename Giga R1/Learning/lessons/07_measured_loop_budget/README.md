# Lesson 07 — Measured cooperative-loop budget

## Main question

Can a cooperative loop produce evidence that it services required work often
enough under a declared workload?

This lesson integrates already-understood debounce, press-duration, and traffic
policies. Its one new primary concern is **measured timing evidence**, centered
on a host-tested service-point monitor. Result windows, gesture routing, and the
named stall path are supporting integration/instrumentation glue. Together they
replace “the loop seems fast” with named intervals, numeric budgets, miss
counters, and a repeatable physical experiment.

> Observed maxima are evidence for one build, board, connection, and workload.
> They are not a proof of worst-case execution time and are not a safety claim.

## Hardware and prerequisites

- completed Lessons 03–06
- unchanged [Stage 1 button circuit](../../docs/stage-1-hardware.md)
- no new hardware

Short press now routes to `PedestrianRequest`; long press requests a status
report. The traffic controller remains the only owner of RGB meaning.

## Predict before running

1. Which interval includes serial reporting: required-work duration or the next
   start-to-start service gap?
2. Does a value exactly equal to a maximum budget pass or fail?
3. Why is required-work duration available on the first pass but service gap is
   not?
4. If a timing-result line takes time to print, which measurement window records
   that cost?
5. Can the largest value seen in a 30-second run establish a hard upper bound?

## Declared teaching requirements

These are starting requirements to test, not claims that the physical board has
already met them:

| Requirement | Initial target | Miss rule |
|---|---:|---|
| maximum service-start gap | 2000 µs | `gap > 2000` |
| maximum required-work duration | 500 µs | `work > 500` |
| maximum timed traffic-transition lateness | 3 ms | `lateness > 3` |
| result window | 30,000 ms | report after elapsed time reaches/exceeds it |
| normal-run misses | zero | evaluate separately for all three metrics |

Exact equality passes. The code uses `>` rather than `>=`; host tests pin down
the gap and required-work boundaries, and the transition-lateness aggregation
has its own exact-boundary tests.

Start-to-start gap alone does not bound physical edge-to-event latency because
the D2 read occurs inside required work and `millis()` has finite
representation. If later analysis establishes **hard** 2 ms gap and 0.5 ms work
bounds, a deliberately conservative reasoning budget is
`25 ms + 2 × (2 ms + 0.5 ms)`, plus timer-quantization allowance. Finite-run
observed maxima do not establish those hard bounds; this calculation is a model
to challenge, not a guarantee.

## The two microsecond intervals

```text
previous service start
        |
        |<------------- service-start gap ---------------->|
        |                                                   |
        v                                                   v
   prior loop work, monitor, diagnostics, runtime      service_start_us
                                                            |
                                                            | millis(), D2 sample
                                                            | debounce
                                                            | press interpretation
                                                            | gesture routing
                                                            | traffic step + commit
                                                            | required RGB write
                                                            v
                                               required_work_finished_us
                                                            |
                                                            | monitor bookkeeping
                                                            | serial diagnostics
                                                            `-> next gap includes these
```

`service_start_us` is captured immediately before the required path.
`required_work_finished_us` is captured after any already-decided RGB update and
before monitoring or printing.

- **Service-start gap** is the end-to-end cooperative responsiveness metric. It
  includes all work after the previous service point, including serial output.
- **Required-work duration** localizes how much of that gap the essential path
  consumes. It excludes monitoring and diagnostics by definition.
- **Traffic transition lateness** remains controller-domain evidence measured in
  milliseconds. It is not folded into the generic microsecond monitor.

The scopes are intentionally different. A small required-work maximum alongside
a large service-gap maximum points toward diagnostics or other loop work; both
large points toward the required path itself.

## Architecture and event routing

```text
service start (`micros`)
       |
D2 -> debouncer -> Pressed/Released -> press-duration policy
                                           |
                         +-----------------+----------------+
                         |                                  |
                     ShortPress                         LongPress
                         |                                  |
              PedestrianRequest                       status request
                         |                                  |
              traffic pure step                            |
                         |                                  |
              model commit + RGB write                     |
                         |                                  |
required work finish (`micros`)                            |
       |                                                    |
service-budget pure step -> counters/maxima                 |
       |                                                    |
       +---------------- diagnostics/reporting <------------+
                            |
                     cost appears next gap
```

Routing is explicit in the small pure `routeGesture()` production function:

```cpp
ShortPress -> PedestrianRequest
LongPress  -> no traffic event + status_requested
None       -> neither
```

The traffic controller still steps on every pass because a timed transition can
be due without input. A short gesture delivered exactly at a busy-state deadline
is ignored while the timed transition proceeds, just as Lesson 05 declared.
Integration tests cover release delivery at 6000 ms versus 6001 ms.

## Service-monitor value model

`observeService()` accepts a complete model, two timestamps, and two budgets,
then returns a complete next model plus evidence for the current pass.

| Field | Meaning |
|---|---|
| `has_previous_start` | whether a start-to-start interval can be computed |
| `previous_start_us` | prior service point, retained across report windows |
| `observation_count` | passes with a measured work duration |
| `gap_observation_count` | passes with a prior start available |
| `max_observed_start_gap_us` | largest gap in the current result window |
| `max_observed_required_work_us` | largest required interval in the window |
| `start_gap_miss_count` | gaps strictly over budget |
| `required_work_miss_count` | work intervals strictly over budget |

The first observation measures work but cannot invent a previous start, so its
gap is marked unavailable. `beginNextServiceWindow()` clears counts and maxima
but preserves the previous start. Consequently, formatting and printing
`TIMING_RESULT` appears in the next window's first measured gap instead of
vanishing at a reset boundary.

`observeLateness()` applies the same value-model pattern to controller-provided
lateness, but the sketch calls it only for `WarningElapsed` and `StopElapsed`.
Its observation count, maximum, strict-over-budget miss count, wrap policy, and
window reset are host-tested independently of traffic transition logic.

All counters are `uint32_t` diagnostics and wrap modulo 2^32. Maxima do not
saturate or control behavior. The test suite seeds counters at `UINT32_MAX` so
the wrap policy is executable rather than implied.

## Clock and rollover contract

The monitor explicitly stores the low 32 bits of `micros()` and computes
unsigned differences:

```cpp
start_gap_us = service_start_us - previous_start_us;
required_work_us = required_work_finished_us - service_start_us;
```

That 32-bit microsecond domain wraps after about 71.6 minutes. Subtraction works
across one wrap provided timestamps progress modulo 2^32 and neither measured
interval contains a complete unobserved wrap. Start and finish must belong to
the same loop pass. A 30-second reporting window is deliberately much shorter.

`micros()` and `millis()` keep separate unit-bearing variables. The code never
subtracts one clock domain from the other.

## Ownership and code tour

| Component/function | Owned responsibility |
|---|---|
| `ButtonDebouncer` | sampled electrical stability and accepted edges |
| press-duration model | edge pairing, threshold policy, gesture/fault evidence |
| traffic model | traffic state, request policy, cycle/lateness evidence |
| `service_stats` | generic gap/work counts and observed maxima |
| `transition_lateness_stats` | generic tested aggregation, fed only timed traffic-transition evidence |
| `routeGesture()` | tested production mapping from gesture to traffic/status effects |
| `observeService()` | pure unsigned interval/budget policy; no Arduino vocabulary |
| `observeLateness()` | pure exact-boundary/max/miss aggregation for relevant lateness values |
| `beginNextServiceWindow()` | reset window statistics without erasing report cost |
| RGB adapter | traffic intent and active-low electrical writes only |
| report functions | format frozen evidence after required work ends |
| `loop()` | establish boundaries, compose policies, commit once, then diagnose |

The lesson-local prerequisite files are byte-identical snapshots of Lessons
04–06. Copy checks keep them honest while the standalone-sketch benefit remains
visible. Their repetition becomes the motivation for the Stage 3 extraction,
not an abstraction introduced before its cost is understood.

## Run native tests first

```sh
make -C "Giga R1/Learning" test-loop-budget
```

This target runs two transparent executables:

- service-budget unit tests: first sample, below/exact/above limits, independent
  and simultaneous misses, maxima, window reset, counter wrap, zero budgets,
  and both timestamp-rollover paths;
- integration tests: all gesture routes, short release at and just after a red
  deadline, one raw-sample-through-debouncer composition trace, and proof that a
  long press requests status but not traffic.

The direct policy-test commands are:

```sh
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/07_measured_loop_budget/service_budget.cpp" \
  "Giga R1/Learning/lessons/07_measured_loop_budget/host_tests/service_budget_tests.cpp" \
  -I"Giga R1/Learning/lessons/07_measured_loop_budget" \
  -o /tmp/service_budget_tests
/tmp/service_budget_tests

c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/07_measured_loop_budget/press_duration.cpp" \
  "Giga R1/Learning/lessons/07_measured_loop_budget/gesture_routing.cpp" \
  "Giga R1/Learning/lessons/07_measured_loop_budget/traffic_controller.cpp" \
  "Giga R1/Learning/lessons/07_measured_loop_budget/host_tests/integration_tests.cpp" \
  -I"Giga R1/Learning/lessons/07_measured_loop_budget" \
  -o /tmp/lesson07_integration_tests
/tmp/lesson07_integration_tests
```

## Build and observe on GIGA

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/07_measured_loop_budget"
```

Startup prints the exact configuration. Every completed window prints one
fixed-shape result similar to:

```text
TIMING_CONFIG gap_budget_us=2000 work_budget_us=500 transition_late_budget_ms=3 window_ms=30000
TIMING_RESULT window=1 elapsed_ms=30000 observations=... gaps=... gap_max_us=... gap_misses=... work_max_us=... work_misses=... timed_transitions=... transition_late_max_ms=... transition_late_misses=...
```

Do not fill in the ellipses from expectation. Record the board's actual line,
core version, monitor state, host, and cable in a lab note.

### Three declared runs

1. **Idle baseline:** leave the button alone for one complete window.
2. **Functional load:** within one window, make a short request that completes a
   traffic cycle, another short request while busy, and a long status request.
3. **Observer experiment:** repeat the idle conditions while deliberately adding
   a fixed-rate diagnostic line in the exercise below. Compare, do not merge,
   the result records.

A long press prints the current `STATUS` without resetting a window. Serial
formatting occurs after measurement and is charged to the next service gap.
USB CDC behavior depends on the actual host/connection; the nominal serial baud
setting is not a valid transmission-time bound.

### Deliberate timing violation

`INJECTED_STALL_MS` is zero in the checked-in sketch. For a controlled test:

1. change it to `20`;
2. compile/upload;
3. send `x` once through Serial Monitor;
4. use a long press or the next result line to observe a gap above 20,000 µs and
   an increased miss count;
5. restore the constant to zero and rerun the normal workload.

The `delay()` call exists only in this named fault-injection path. Do not confuse
a successful violation experiment with acceptable normal behavior.

## Measurement limits

- Host tests prove arithmetic/policy for supplied values, not GIGA timing.
- The monitor itself has execution cost; that cost appears in the next gap but
  is outside the required-work interval by definition.
- `micros()` resolution, call overhead, interrupt activity, USB buffering, and
  runtime jitter require physical observation.
- A finite observed maximum says nothing about untested workloads or rare paths.
- Software RGB-write time is not proof of the physical pin-transition time.
- A logic analyzer can add higher-resolution evidence when connected according
  to the hardware checklist, but probe thresholds/loading and capture window
  still matter.
- Traffic deadline lateness and input-service gap are related but not identical;
  each has its own clock, unit, and policy.

## Diagnose by layer

| Observation | Likely layer | First check |
|---|---|---|
| no `TIMING_CONFIG` | tool/upload/serial | prove Lesson 00 and verify port/monitor settings |
| work misses but gaps are only slightly larger | required path or overly tight work budget | compare work maximum across idle and actual transition passes |
| large gap misses with small work maximum | diagnostics, injected block, or other loop work | inspect serial/fault-injection workload before changing core policy |
| traffic lateness misses without a matching current-window gap | reporting-window boundary or clock-domain interpretation | check the next window and keep µs/ms evidence separate |
| `observations = gaps + 1` only in first window | expected first-sample policy | subsequent windows preserve the previous start, so counts should match |
| short press does not request traffic | gesture duration/routing | find `GESTURE kind=` before inspecting the traffic controller |
| RGB and traffic text disagree | output adapter | compare traffic state, pure RGB mapping test, then active-low writes |
| one 20 ms injected stall causes no miss | wrong uploaded constant/build or command path | confirm startup build and `STALL_INJECTION duration_ms=20` |

## Exercises

1. **Budget boundary:** change a host test from 2000 to 2001 µs and predict the
   exact counter/flag change before running it.
2. **Observer effect:** add a compile-time 100 ms progress-report interval after
   required work. Compare identical idle runs at 1000, 100, and 10 ms.
3. **Localization:** add one expensive calculation inside required work and one
   after it. Predict which maximum changes in each case.
4. **Window bug:** reset `has_previous_start` at every result boundary and show
   how report cost disappears from the evidence.
5. **Requirements:** justify a different service-gap target from an application
   need, then update requirement, constant, test, and recorded run together.
6. **External trace:** optionally pulse a separately owned 3.3 V GPIO around the
   required-work region and compare software and instrument evidence. Update the
   wiring/ownership table before connecting a probe.

## Completion gate

Explain both measured intervals and everything inside/outside them; derive the
conditional debounce-response budget; pass unit, integration, rollover, and
full compile gates; record idle, functional, and observer-effect physical runs;
create and then remove one deliberate 20 ms violation; and explain why the
largest observed value is evidence rather than a guaranteed worst case.

This completes the designed Stage 1 sequence. Record its physical evidence,
then read the [Stage 2 hardware guide](../../docs/stage-2-hardware.md) before
wiring the potentiometer and continuing to
[Lesson 08 — Triggered raw ADC observer](../08_adc_observer/README.md).

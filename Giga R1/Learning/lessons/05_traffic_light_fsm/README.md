# Lesson 05 — Traffic-light state machine

## Main question

How do trustworthy input events and elapsed time drive explicit application
behavior without hiding state in control flow?

This lesson integrates the debouncer as an unchanged prerequisite and adds one
new mechanism: a finite-state controller expressed as a pure policy step.

> This is a behavioral learning model using one RGB indicator. It is not a
> safety-rated traffic controller and must not control real traffic.

## Hardware and prerequisites

- completed Lessons 03 and 04
- unchanged [Stage 1 button circuit](../../docs/stage-1-hardware.md)
- no new hardware

## Demonstrated behavior

```text
start: green (vehicles go)
          |
          | one debounced press
          v
       yellow for 2000 ms
          |
          v
        red for 4000 ms
          |
          v
       green, ready again
```

A debounced `Pressed` event delivered during yellow or red is ignored and
counted rather than queued. Magenta is reserved for a latched internal fault.
Normal operation contains no `delay()`.

## Predict before running

1. Which state owns the indefinite wait for a request?
2. If a debounced request is delivered exactly when yellow expires, is it
   accepted for a new cycle or ignored as a request made while busy?
3. If the loop is delayed by 3 seconds near a deadline, should the controller
   skip red, shorten red, or begin a full red phase late?
4. Which function knows RGB channel intent, and which function knows that the
   physical channels are active-low?
5. Why does a button held during boot not immediately start a cycle?

## Architecture

```text
D2 electrical level
        |
readObservedButtonState()             input adapter: LOW -> Pressed
        |
ButtonDebouncer::update()              stateful prerequisite
        |
Pressed / Released / None
        |
controllerEventFrom()                  only Pressed -> request
        |
stepTrafficController(model,event,time) pure application policy
        |                 |
        |                 `-> reason, lateness, counters
        v
next model -> rgbIntentFor(state)       pure logical output policy
        |
writeRgbIntent()                        active-low GIGA adapter
        |
LEDR / LEDG / LEDB
```

The controller has no Arduino calls, pins, globals, printing, callbacks, or
dynamic allocation. It takes a complete value and returns a complete next value.

## Transition table

`age` means unsigned `now_ms - state_entered_at_ms`.

| Starting state | Event/guard | Next state | Observable policy |
|---|---|---|---|
| `VehiclesGo` | no request | same | remain green indefinitely |
| `VehiclesGo` | request | `VehiclesWarning` | accept/count request; yellow starts now |
| `VehiclesWarning` | age < 2000 ms | same | any request is ignored/counts busy |
| `VehiclesWarning` | age >= 2000 ms | `VehiclesStopped` | red starts now; report lateness |
| `VehiclesStopped` | age < 4000 ms | same | any request is ignored/counts busy |
| `VehiclesStopped` | age >= 4000 ms | `VehiclesGo` | green starts now; count completed cycle |
| `Fault` | valid request | same | preserve original fault; count request ignored |
| `Fault` | no request or invalid event representation | same | preserve original fault and entry time |
| invalid internal state | any | `Fault` | `InvalidState` wins; display magenta |
| valid non-fault state | invalid event representation | `Fault` | record `InvalidEvent`; display magenta |

The starting state decides request treatment. Therefore a request on the exact
same pass as a yellow/red deadline is counted as ignored, and the timed
transition still occurs. The priority is explicit rather than an accident of
`if` statement order.

### Which time defines a request?

The controller classifies a request at the `now_ms` when the debouncer emits
`Pressed`, not at the first raw electrical edge. For example, with a 25 ms
interval, a raw press first sampled 20 ms before red ends is still pending when
the controller returns to green. If it remains pressed, its event is delivered
5 ms later and starts a new cycle. A candidate accepted while red is still
active is instead ignored.

This is not a race hidden in the code; it is the declared composition policy.
The host suite includes both sides of that boundary. A future product could
carry the first-edge timestamp or freeze input near a transition, but either
choice would be a new policy with new tests.

Each call makes at most one transition. A late call anchors the next phase at
the actual `now_ms`; it never performs rapid catch-up or skips a visible state.
Thus a stall can extend a phase but cannot shorten the following phase.

## Output intent and electrical adaptation

| Controller state | Logical RGB intent | Appearance |
|---|---|---|
| `VehiclesGo` | green on | green |
| `VehiclesWarning` | red + green on | approximate yellow |
| `VehiclesStopped` | red on | red |
| `Fault` or invalid | red + blue on | magenta |

`rgbIntentFor()` knows application meaning but not voltage polarity.
`writeRgbIntent()` alone converts `channel_on` into `LOW` for this common-anode
LED. Red and green channel brightness may make “yellow” look more amber; color
appearance is not state evidence by itself, so serial also names the state.

## State and ownership

| State/resource | Storage owner | Mutation authority |
|---|---|---|
| raw D2 polarity | input adapter | `readObservedButtonState()` |
| debounce candidate/stable/timestamp | `ButtonDebouncer` | `reset()` and `update()` |
| `traffic_model` storage | `.ino` orchestrator | initialized globally/setup; in `loop()`, replaced only by `StepResult.next` |
| traffic transitions and counters | pure controller policy | `stepTrafficController()` |
| state-to-color meaning | pure output policy | `rgbIntentFor()` |
| active-low RGB pins | output adapter | `configureRgbLedPins()` and `writeRgbIntent()` |
| heartbeat timestamp | diagnostics task | `updateHeartbeat()` |
| USB serial | diagnostics adapter | report functions only |

The model carries accepted, ignored, and completed-cycle counters. Those values
are part of policy evidence and therefore change in the same pure step as state.
They are `uint32_t` diagnostic counters and intentionally wrap modulo 2^32; no
control decision depends on their ordering. A model passed to the step function
must originate from `makeInitialController()` or an earlier returned `next`.
State and event enum values are checked defensively, while other model-field
coherence is that caller contract rather than a general memory-integrity check.

## Why production logic is split into `.h` and `.cpp`

- `traffic_controller.h` declares the vocabulary and function contracts.
- `traffic_controller.cpp` is the single production implementation compiled by
  both Arduino and the native host test.
- `05_traffic_light_fsm.ino` owns hardware adapters and orchestration.
- `host_tests/traffic_controller_tests.cpp` supplies deterministic models,
  events, and timestamps.

The lesson contains a byte-for-byte copy of Lesson 04's small debouncer header
so it remains an independent Arduino sketch. `make check-lesson-copies` detects
drift. This duplication is an explicitly recorded temporary tradeoff; Stage 3
will extract a shared library only after multiple consumers and tests justify
the packaging abstraction.

## Code tour

| Function/group | Responsibility and owned effects |
|---|---|
| `readObservedButtonState()` | samples D2 and performs the only active-low input conversion |
| `ButtonDebouncer::update()` | advances sampled-input policy and may emit one edge event |
| `controllerEventFrom()` | maps only `Pressed` to the application's request vocabulary |
| `stepTrafficController()` | pure transition policy: returns next model plus evidence without touching hardware |
| `rgbIntentFor()` | pure mapping from application state to logical channel intent |
| `configureRgbLedPins()` / `writeRgbIntent()` / `applyTrafficOutput()` | initialize and mutate the active-low RGB hardware boundary |
| name/report functions | format diagnostics after decisions; they do not change policy |
| `updateHeartbeat()` | owns its periodic-report timestamp and offers status without delaying intentionally |
| `setup()` | establishes pin/serial/boot policy and applies the initial output |
| `loop()` | samples once, composes input and policy, commits one result, then applies/reports effects |

## One loop pass, in order

1. Read `millis()` once.
2. Sample D2 once and convert it to a logical button state.
3. Update the debouncer.
4. Map only a `Pressed` edge to `PedestrianRequest`.
5. Step the controller even when there is no request because time may be due.
6. Replace stored model with `result.next`.
7. If state changed, apply GPIO **before** diagnostic printing.
8. Report transition/ignored request, then offer the heartbeat a turn.

Applying output first keeps a potentially blocking serial write from delaying an
already-decided transition.

## Run native tests

```sh
make -C "Giga R1/Learning" test-traffic
```

The traffic tests cover initial state, exact boundaries, busy requests,
simultaneous request/deadline behavior, late-service policy, timestamp rollover,
fault entry/latching, counters, every RGB intent, and the debounce/controller
delivery-time boundary. `make -C "Giga R1/Learning" test-host` remains the aggregate
native gate.

The direct command, with no hidden test runner, is:

```sh
c++ -std=c++14 -Wall -Wextra -Wpedantic -Werror \
  "Giga R1/Learning/lessons/05_traffic_light_fsm/traffic_controller.cpp" \
  "Giga R1/Learning/lessons/05_traffic_light_fsm/host_tests/traffic_controller_tests.cpp" \
  -I"Giga R1/Learning/lessons/05_traffic_light_fsm" \
  -o /tmp/traffic_controller_tests
/tmp/traffic_controller_tests
```

## Build and observe on GIGA

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/05_traffic_light_fsm"
```

After upload, one press should produce transitions like:

```text
transition=REQUEST_ACCEPTED state=VEHICLES_WARNING ...
transition=WARNING_ELAPSED state=VEHICLES_STOPPED ...
transition=STOP_ELAPSED state=VEHICLES_GO ...
```

Press and release early enough during yellow or red that the 25 ms debounce
interval completes before green. The state continues normally and the ignored
count increases. Then deliberately begin a press within the final 25 ms of red
and compare the delivery-time rule above. A held button produces one debounced
press rather than repeated cycles. A button held during boot becomes the
initial stable state, so it must be released and pressed again.

## Timing and failure boundaries

- Unsigned subtraction handles one `millis()` rollover; unobserved complete
  wraps remain ambiguous.
- `transition_lateness_ms` exposes scheduling delay rather than hiding it.
- An open/disconnected button looks like released under `INPUT_PULLUP`;
  detecting disconnection would require a supervised circuit.
- A stuck-low button generates one press, not repeated requests.
- Invalid internal enum values latch `Fault`; only reset/reinitialization clears
  it. Native tests inject these values because normal input cannot.
- For a non-fault state, an invalid event takes precedence over a simultaneous
  timed deadline and enters `Fault`. Once faulted, the original fault reason and
  entry timestamp remain latched even if later event data is invalid.
- Requests received while fault-latched are reported as `IGNORED_FAULT`, not as
  ordinary busy requests.
- The firmware cannot detect a failed LED channel without output feedback.
- Serial absence does not prevent control because startup waiting is bounded.
  Serial output remains the only potentially blocking normal-operation boundary.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| no startup text or color | tool/upload or output setup | prove Lesson 00 still works before changing policy |
| button status never changes | circuit/input adapter | power off, inspect D2-to-button-to-GND wiring, then run Lesson 03 |
| raw edges exist but no request | debounce/event mapping | run Lesson 04 and compare observed stability with the 25 ms policy |
| correct transition text, wrong color | RGB intent or output adapter | compare named state, `rgbIntentFor()` test, and active-low writes in that order |
| phase lasts longer than configured | loop service or serial blocking | inspect `late_ms`; a late call extends this teaching policy |
| request near red/green boundary surprises you | composition timing | locate when `Pressed` was emitted, not only when contact first moved |
| magenta and `fault_reason` | controller model/event integrity | preserve the transcript and reproduce with the matching native fault test |

## Exercises

1. **Trace:** walk one nominal cycle through the transition table and model
   fields before running a test.
2. **Policy:** change busy requests from “ignore” to a one-bit pending request.
   Define exactly when it is consumed and add tests first.
3. **State:** add a one-second all-red clearance state. Update transition table,
   policy, RGB intent, tests, and expected transcript.
4. **Timing:** replace “start next phase now” with scheduled catch-up. Demonstrate
   a stall and decide how many transitions one call may make.
5. **Fault injection:** alter a host model to an invalid state and explain why
   magenta output is defensive evidence, not proof the hardware is safe.
6. **Architecture:** move serial printing before `applyTrafficOutput()` and
   explain the timing boundary that change introduces; then restore it.
7. **Composition:** change the near-end-of-red integration test so the first raw
   press is sampled 26 ms before the deadline; predict why its classification
   changes before running it.

## Completion gate

Trace D2 through debounce, application event, policy, logical RGB intent, and
active-low GPIO; explain simultaneous-event and late-deadline policies; run all
host tests; demonstrate accepted and ignored requests; and add one tested state
or pending-request policy without replacing the implementation wholesale.

Next: [Lesson 06 — Press-duration events](../06_press_duration_events/README.md).

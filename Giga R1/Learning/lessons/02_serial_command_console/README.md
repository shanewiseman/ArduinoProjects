# Lesson 02 — Serial command console

## Main question

How do we keep device input, application decisions, hardware writes, and
diagnostics understandable as behavior grows?

This lesson turns USB serial bytes into color requests while a periodic status
task continues to run. It remains one file, but explicit sections expose the
dependency directions that later become separate modules.

## Prerequisite and hardware

- completed Lessons 00 and 01
- GIGA R1 WiFi and USB-C cable only
- a serial monitor capable of sending text

## Predict before running

1. Which output-adapter region is the only layer that knows RGB is active-low?
2. Which function is allowed to change the requested application color?
3. If 100 command bytes arrive together, can input permanently starve the
   heartbeat?
4. Are newline characters accepted, rejected, or ignored? How does that affect
   the counters?
5. What should happen for `x`, and how will you know it happened?

## Architecture and data flow

```text
USB serial bytes
      |
      v
pollSerialInput()             input adapter: at most one byte/pass
      |
      v
handleCommand()               application command policy
      |
      v
setRequestedColor()           owns requestedColor transition
      |
      v
writeColorToHardware()        output adapter: enum -> active-low GPIO
      |
      v
onboard RGB LED

updateHeartbeat() ----------> printStatus() ----------> USB serial text
```

The important dependency rule is that application policy speaks in `LedColor`,
not in pin numbers or voltage levels. The output adapter translates that intent
into board-specific actions. It also establishes the active-low off state before
the serial startup wait.

## State and ownership

| State | Written by | Read by | Failure visibility |
|---|---|---|---|
| `requestedColor` | `setRequestedColor()` | hardware adapter and status | status line |
| `acceptedCommandCount` | command policy before executing a valid command | status | monotonically increasing count |
| `rejectedCommandCount` | command policy for unknown bytes | status | error line and count |
| `lastHeartbeatAtMs` | heartbeat task | heartbeat task | periodic status stops if loop stalls |

One nuance is deliberately left visible: `handleCommand()` prints responses as
well as deciding policy. In Stage 3, tests will motivate separating returned
events/results from the serial diagnostics adapter.

## Protocol

This is a one-byte teaching protocol, not a production protocol:

| Byte | Meaning |
|---|---|
| `r`, `g`, `b` | red, green, or blue |
| `w` | all three channels on (nominal white) |
| `o` | all channels off |
| `s` | print current state and counters |
| `?` | print help |
| whitespace | ignored |
| anything else | reject, report, and count |

No Arduino `String` is needed. A byte arrives, is classified, and is discarded.
Memory use therefore does not grow with command history.

## Fairness and blocking

`pollSerialInput()` consumes at most one byte during each loop pass. This gives
the heartbeat a scheduling opportunity even when input is continuously queued.
That is a simple fairness rule.

The serial prints can still block below this architecture if the transport
buffer fills or host behavior stalls. The message rate is intentionally small;
later protocol lessons introduce bounded queues, throughput budgets, and drop or
backpressure policies.

## Build and interact

```sh
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/02_serial_command_console"
```

Upload, open Serial Monitor at 115200 baud, and send this sequence one character
at a time or as one string:

```text
rgbwos?x
```

You should see the LED follow valid color requests, periodic status reports,
help output for `?`, and one rejected command for `x`. Your monitor may append a
newline; it is ignored.

## Exercises

1. **Guided:** add `c` for cyan (green + blue). Change the enum, hardware
   mapping, name mapping, help, and command policy. List every changed layer.
2. **Fault injection:** change `pollSerialInput()` to drain all available bytes
   in a `while` loop, then continuously send input. Explain when that alternative
   is safe and when it can violate fairness.
3. **Ownership:** directly assign `requestedColor` in one command case. Explain
   which invariant and observable behavior this bypasses, then restore the
   single transition function.
4. **Protocol:** design a line command such as `color=red`. Before coding, define
   maximum length, buffer ownership, timeout, malformed input behavior, and
   whether partial commands allocate memory.
5. **Architecture:** change `handleCommand()` to return an enum event without
   printing or touching hardware. Which new function should orchestrate the
   event, state transition, output, and response?

## Completion gate

Trace one byte from USB input to GPIO, identify each state owner and blocking
boundary, add one multi-channel color through every relevant layer, and explain
why this separation will make a different input transport or output device
easier to add.

Next: read the [Stage 1 hardware guide](../../docs/stage-1-hardware.md), wire the
button with power disconnected, then continue to
[Lesson 03 — Raw button observer](../03_raw_button_observer/README.md).

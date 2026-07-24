# Lesson 00 — Board checkout

## Main question

Can you prove every link in the source → compiler → uploader → board → human
feedback loop with only onboard hardware?

This is intentionally a small, partly blocking program. Its limitation becomes
the motivation for Lesson 01.

## Hardware and prerequisites

- Arduino GIGA R1 WiFi
- data-capable USB-C cable
- completed [toolchain setup](../../docs/setup.md)
- no external wiring

## Predict before running

Read `loop()` and answer these before uploading:

1. In what order should the colors appear?
2. How long is one entire cycle, including dark gaps?
3. What happens to the sequence if no serial monitor is ever opened?
4. Why does `LOW` mean “on” for this LED?

Write down your answers. A prediction turns blinking lights into evidence.

## Architecture

```text
startup
  |
  +-> configure RGB pins -> all channels off
  |
  +-> start USB serial -> wait at most 2 seconds
  |
  `-> setup() returns
          |
          v
       loop() forever
          |
          +-> red on -> delay -> off -> delay
          +-> green on -> delay -> off -> delay
          `-> blue on -> delay -> off -> delay
```

State is minimal: the current instruction location implicitly represents the
current phase. That makes the program easy to read, but it also means nothing
else in `loop()` can run during a `delay()`.

## Electrical detail: active-low

The onboard RGB part is common-anode. Its three color channels share a positive
connection, and a microcontroller pin turns a channel on by pulling its other
side low. Therefore:

| Pin write | Voltage relationship | Channel state |
|---|---|---|
| `LOW` | current can flow toward ground | on |
| `HIGH` | little/no voltage across the LED | off |

The names `LED_ON` and `LED_OFF` keep that board-level fact out of application
logic. This is a tiny example of a hardware-adaptation layer.

## Code tour

- Constants state rates and durations once and include units in their names.
- `configureRgbLedPins()` pairs each output-mode change with the active-low off
  level immediately, before any serial wait begins.
- `turnAllColorsOff()` owns the rule for a fully dark RGB LED.
- `showOneColor()` performs one complete, blocking phase.
- `setup()` establishes safe output states before starting diagnostics.
- The serial wait has a timeout. An absent PC must not prevent standalone
  firmware from reaching `loop()` forever.
- `loop()` states the intended sequence without pin-level noise.

## Build and observe

From the repository root:

```sh
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/00_board_checkout"
```

Upload using the IDE or the command in [setup.md](../../docs/setup.md), then open
Serial Monitor at 115200 baud. You should repeatedly see:

```text
LED: red
LED: green
LED: blue
```

and see the matching onboard colors. The startup banner may be missed if the
monitor opens after the two-second wait; the repeating color messages should
still appear.

## Failure diagnosis

| Observation | Most likely layer to inspect |
|---|---|
| Source does not compile | selected board/core and the first compiler error |
| Compile succeeds but upload fails | port ownership, cable, selected port, bootloader |
| Power LED on but no RGB sequence | wrong firmware/board target or upload did not start |
| RGB works but no text | serial monitor port or baud; monitor may have opened late |
| Colors are mixed/unexpected | verify the exact board and core mappings |

## Exercises

1. **Guided:** change only `COLOR_ON_TIME_MS` and `DARK_TIME_MS` to make the
   nominal delay budget for a full cycle exactly 3 seconds. Show the arithmetic;
   explain why execution and serial overhead make wall time slightly longer.
2. **Prediction:** swap `LED_ON` and `LED_OFF`. Predict the visible pattern first,
   then test it and explain the result electrically.
3. **Fault injection:** replace the bounded serial wait condition with
   `while (!Serial) {}`. Run once with the monitor closed. Explain why this is a
   product reliability problem, then restore the timeout.
4. **Extension:** add cyan (green + blue) without changing `showOneColor()`.
   Notice why the current one-pin interface resists multi-channel colors; this is
   a useful design limitation, not a reason to hide it.

## Completion gate

You are done when you can explain the active-low LED, identify both blocking
boundaries, calculate the cycle duration, complete one modification, and recover
the original known-good behavior.

Next: [Lesson 01 — Timing without blocking](../01_timing_without_blocking/README.md).

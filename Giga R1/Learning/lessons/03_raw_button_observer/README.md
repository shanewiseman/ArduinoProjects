# Lesson 03 — Raw button observer

## Main question

What signal does a mechanical button actually produce before software decides
what one “press” means?

This lesson intentionally does **not** debounce. It converts voltage level into
a logical name and timestamps every transition the polling loop observes.

## Hardware and prerequisite

- completed Lessons 00–02
- the button circuit in [Stage 1 hardware](../../docs/stage-1-hardware.md)
- no external LED

## Predict before running

1. What raw level should D2 have while the button is released?
2. Why does pressing the button produce `LOW` rather than `HIGH`?
3. How many raw edges would an ideal press-and-release produce?
4. If one press produces six edges, is the code necessarily wrong?
5. Which fast edges could this serial-based observer fail to capture?

## Electrical model

`INPUT_PULLUP` weakly connects the input toward the board's logic supply. The
button provides a much lower-resistance path to ground when pressed.

```text
released                            pressed

3.3 V                               3.3 V
  | internal pull-up                  | internal pull-up
  +------ D2 reads HIGH               +------ D2 ---- button ---- GND
            button open                             reads LOW
```

“Raw level” and “logical meaning” are deliberately separate:

```cpp
const bool pressed = (rawLevel == LOW);
```

That conversion is the input-adapter boundary. Application logic should later
consume `pressed`, not repeatedly remember the circuit polarity.

## Architecture

```text
D2 voltage
   |
digitalRead()
   |
raw HIGH/LOW ---- compare with previousRawLevel
                         |
                    only if changed
                         |
              timestamp + edge counter
                         |
                    USB serial log
```

| State | Owner | Purpose |
|---|---|---|
| `previousRawLevel` | edge observer | detect a raw transition |
| `previousEdgeAtUs` | edge observer | hold the timestamp reference for the next `dt_us` calculation |
| `rawEdgeCount` | diagnostics | show that one physical action can produce many edges |

The current instruction location is no longer being used as a delay-based state.
`loop()` polls continuously and prints only on a detected change.

### Function tour

| Function | One responsibility |
|---|---|
| `rawLevelMeansPressed()` | translate active-low electrical input into application meaning |
| `rawLevelName()` / `logicalStateName()` | translate values into diagnostic text |
| `printInitialState()` | report the setup sample without calling it an edge |
| `printRawEdge()` | format one already-detected transition |
| `setup()` | configure D2 and serial, then establish the initial sample and timestamp |
| `loop()` | take one sample, reject unchanged input, and record a changed input |

## Build and observe

```sh
arduino-cli compile --warnings all \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/03_raw_button_observer"
```

Open Serial Monitor at 115200 baud. With correct wiring, startup should report
`raw=HIGH logical=RELEASED`. Press and release slowly ten times. A transition
looks like:

```text
edge=7 raw=LOW logical=PRESSED dt_us=842301
```

Some physical actions may show alternating edges separated by microseconds or
milliseconds. Record the largest apparent bounce interval from several presses
and releases. Do not assume your sample is a universal button specification.

For the first reported edge, `dt_us` is the time since the initial D2 sample in
`setup()`, because no earlier edge has been observed. From the second edge on,
it is the time between two observed edges.

## Measurement limitations

- `digitalRead()` and the polling loop sample discrete moments; an edge can occur
  and disappear between samples.
- Whether polling is adequate depends on the largest gap between samples and the
  shortest signal the application must detect. This sketch does not yet measure
  that worst-case gap.
- Formatting and sending a log line takes time, so logging changes observation.
- `micros()` gives software timestamps, not an oscilloscope trace.
- USB buffering can delay when a line appears on the PC without changing the
  timestamp captured on the board.
- The subtraction form remains valid across the 32-bit `micros()` wrap, but it
  cannot reveal one or more complete wraps that went unobserved.

This evidence is sufficient to motivate debounce. It is not sufficient to
characterize nanosecond-scale electrical behavior.

## Failure diagnosis

Disconnect power before touching wiring or using continuity mode.

| Observation | Likely cause | Safe first check |
|---|---|---|
| Always `PRESSED` | same internally joined button side, D2 shorted to GND, or held button | unpowered, verify D2-to-GND continuity exists only while pressed |
| Always `RELEASED` | open circuit, wrong header pin, or wrong pair of button legs | unpowered, verify the chosen legs gain continuity when pressed |
| Edges without touching | incorrect/loose wiring, long noisy lead, or another device owns D2 | unpowered, shorten and reseat D2 and GND leads; remove other D2 connections |
| Exactly two edges every time | clean observed sample, or polling missed faster bounce | repeat many trials; use the measurement checklist before comparing an instrument trace |
| Startup text absent | wrong port/baud or monitor connection issue | confirm 115200 baud and selected port, then reset without rewiring |

## Exercises

1. **Truth table:** write the voltage, raw level, and logical state for released
   and pressed before changing any code.
2. **Fault injection:** power off, remove the GND jumper without moving the D2
   connection, then power on and observe. Explain why the pull-up should still
   give a defined released level. Power off again before reconnecting.
3. **Polarity bug:** change `rawLevel == LOW` to `rawLevel == HIGH`. Predict every
   label before running it, then restore the adapter.
4. **Observer effect:** comment out the edge printing but keep counting for five
   seconds, then report the count once. Why might the count differ?
5. **Measurement:** if you have a logic analyzer, capture D2 and compare its edge
   count/timing with the serial observer. Follow the
   [instrument checklist](../../docs/stage-1-hardware.md#logic-analyzer-or-oscilloscope-checklist)
   first, and explain why the finer trace is not automatically correct.

## Completion gate

Draw the pull-up circuit, explain active-low input, capture at least one real
press/release log, distinguish raw edges from logical events, and identify why
the observer can miss edges. Perform, explain, and then restore one exercise
change so the lesson ends from a known source state.

Next: [Lesson 04 — Debounced button](../04_debounced_button/README.md).

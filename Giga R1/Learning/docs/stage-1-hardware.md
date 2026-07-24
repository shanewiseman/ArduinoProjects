# Stage 1 hardware — one trustworthy button input

Stage 1 adds one external signal while keeping the circuit deliberately small.
The same button is used by Lessons 03–07 so code changes can be compared without
rewiring the system each time.

## Parts

- Arduino GIGA R1 WiFi
- normally-open momentary pushbutton
- two jumper wires
- breadboard, if the button does not accept jumper wires directly
- data-capable USB-C cable

Optional measurement tools:

- multimeter for continuity and static voltage;
- logic analyzer or oscilloscope for higher-resolution bounce timing.

No external LED or resistor is required yet; the examples use the GIGA's onboard
RGB LED as their output.

## Wiring

Disconnect board power while changing the circuit.

```text
GIGA D2 ---- normally-open pushbutton ---- GIGA GND
```

The sketch configures D2 as `INPUT_PULLUP`:

```text
button released: internal pull-up -> D2 reads HIGH -> logical released
button pressed:  button connects D2 to GND -> reads LOW -> logical pressed
```

There is no connection to 5 V. The GIGA uses a 3.3 V logic domain. D2 is only
sensing a logic level; do not connect the button between D2 and VIN or 5 V.

The STM32H747 internal pull-up is specified as 30–50 kΩ (40 kΩ typical), so a
pressed button draws roughly 66–110 µA through the pull-up. That is input-bias
current, not permission to use a GPIO as a power output.

Keep D2 configured as `INPUT_PULLUP` while this circuit is attached. If software
changed D2 to `OUTPUT` and drove it high while the button was pressed, the pin
would be hard-shorted to ground.

## Four-leg tactile buttons

Many breadboard buttons have two legs on each side that are permanently joined:

```text
  A ----- A
     gap        press joins side A to side B
  B ----- B
```

Use one A leg and one B leg. If both wires use the same internally joined side,
the input will read pressed all the time. Check with a continuity meter when in
doubt.

## Resource ownership

| Resource | Owner in Lessons 03–07 | Configuration |
|---|---|---|
| D2 | button input adapter | `INPUT_PULLUP`; active-low |
| GND | circuit reference | button return only |
| `LEDG` | Lesson 04 output adapter | active-low accepted-button indicator |
| `LEDR/LEDG/LEDB` | Lessons 05–07 output adapters | active-low onboard RGB indicator |
| USB serial | diagnostics adapter | 115200 baud setting |
| M7 core | whole sketch | default single-core target |

No interrupt owns D2. The main loop polls it frequently. A human-operated button
will probably remain pressed long enough for this polling design to detect it,
but that is a hypothesis until timing is measured. Detection depends on the
largest gap between samples: a signal that begins and ends entirely inside one
gap can be missed. Printing, added work, and blocking calls can enlarge that
gap. Lesson 03 therefore treats individual bounce edges as observations, not as
a complete capture of the electrical waveform.

## What bounce is

Mechanical contacts can make and break several times while settling. The pin
therefore may produce a sequence such as this for one physical press:

```text
released HIGH -> LOW -> HIGH -> LOW -> HIGH -> LOW stable pressed
```

Do not add a capacitor or software debounce before Lesson 03; the point is first
to observe the raw phenomenon. Serial logging is a useful coarse observer but it
changes loop timing and may miss fast edges. A logic analyzer or oscilloscope is
capable of finer timing when used correctly, but higher resolution alone does
not make a measurement authoritative. Probe loading, thresholds, grounding,
sample rate, and the chosen time window all affect the evidence.

## Logic analyzer or oscilloscope checklist

Make instrument connections only while the board is unpowered:

- confirm the instrument input is compatible with a 0–3.3 V signal;
- connect instrument ground to a GIGA GND pin so both devices share a reference;
- connect only the signal input or probe tip to D2;
- leave a logic analyzer's power-supply lead disconnected—the GIGA is powered
  through USB, not through the analyzer;
- treat a bench oscilloscope ground clip as earth-referenced unless its manual
  explicitly says otherwise, and attach that clip only to GIGA GND, never D2,
  3.3 V, VIN, or 5 V;
- inspect the wiring, then power the board and capture the signal.

Power the board off again before moving or removing any instrument lead.

## Pre-power checklist

- Board is disconnected from USB or other power.
- One button side goes to D2.
- The opposite button side goes to a GND pin.
- Nothing in this circuit goes to 5 V or VIN.
- There is no shield driving D2.
- On a four-leg button, the two wires are on opposite internally connected
  sides.

Authoritative pin/electrical references:

- [Official GIGA R1 full pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)
- [Official GIGA R1 datasheet](https://docs.arduino.cc/resources/datasheets/ABX00063-datasheet.pdf)
- [STM32H747XI datasheet](https://www.st.com/resource/en/datasheet/stm32h747xi.pdf)
- [Arduino `pinMode()` reference](https://docs.arduino.cc/language-reference/en/functions/digital-io/pinMode/)

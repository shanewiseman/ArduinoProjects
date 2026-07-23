# Stage 2 hardware — analog input and controlled output

Stage 2 starts with one slow, human-controlled analog input. Later circuits
reuse the same measurement habits to compare PWM with a true DAC. Build only
the circuit named by the current lesson; the later circuits below are plans,
not instructions to attach every signal at once.

## Parts by phase

For Lesson 08 and the first ADC experiments:

- Arduino GIGA R1 WiFi and a data-capable USB-C cable;
- 10 kΩ **linear** potentiometer;
- one 1 kΩ resistor between the potentiometer wiper and A0;
- breadboard and jumper wires.

For voltage calibration:

- a digital multimeter with a DC-voltage range suitable for 0–3.3 V.

For the full later output-comparison gates:

- an oscilloscope with a suitable probe, or a 3.3 V-compatible logic analyzer,
  is required to establish Lesson 13 period and duty; a logic analyzer cannot
  replace analog-level evidence;
- a high-impedance DMM is required for Lesson 14 DAC levels; and
- an oscilloscope is strongly recommended for the direct PWM-versus-DAC shape
  comparison.

Optional extensions use:

- one ordinary red or green LED plus a 470 Ω–1 kΩ series resistor for a
  qualitative PWM-brightness observation;
- a second 1 kΩ resistor for the disabled-by-default DAC-to-A1 loopback, or the
  first resistor after dismantling the potentiometer circuit; and
- one 10 kΩ resistor plus one 1 µF ceramic, non-polarized capacitor for the
  separate filtered-PWM exercise.

Resistor and capacitor tolerances become part of the later measurement rather
than facts to hide. A nominal component value is not a calibrated value.

## Lesson 08 potentiometer circuit

Disconnect USB and every other source of board power before inserting or
moving a wire.

```text
GIGA 3V3 ---- outer terminal
                 /\
                /  \   10 kΩ linear potentiometer
               /____\
GIGA GND ---- outer terminal
                  |
                wiper ---- 1 kΩ ---- GIGA A0
```

The two outer terminals establish a voltage span from GND to 3V3. The wiper
selects a point inside that span. Reversing the two outer terminals only
reverses the knob direction.

The 1 kΩ resistor does not intentionally form a divider with the ADC input;
the ADC input is high impedance in normal use. It limits current if a wiring or
software mistake creates contention while making a slowly adjusted
potentiometer measurement. It is not permission to configure A0 as an output.

### Pre-power checklist

- USB and all other power are disconnected.
- The potentiometer's two outer terminals go only to GIGA 3V3 and GIGA GND.
- The wiper reaches A0 through the 1 kΩ resistor.
- Nothing in this circuit reaches 5 V, VIN, DAC0, or a digital output.
- Nothing is connected to AREF.
- No shield or instrument is driving A0.
- There is no visible loose strand or breadboard row shorting 3V3 to GND.

If the terminal identity is uncertain, use resistance or continuity mode only
while the circuit is unpowered. The wiper-to-end resistance should change as
the shaft turns; the resistance between the two end terminals should remain
approximately constant.

## Voltage and reference contract

The GIGA uses a 3.3 V I/O domain. For this course circuit:

- keep A0 between GND and 3V3;
- never connect A0 or the potentiometer to 5 V or VIN;
- leave AREF physically unconnected and use the board's default reference;
- share GIGA GND with any voltage-measuring instrument.

The STM32H747 ADC conversion range is 0 through `VREF+`. A code near full scale
therefore means “near the active reference,” not automatically “exactly
3.300000 V.” Supply tolerance, reference behavior, ADC error, source impedance,
noise, and quantization all remain in the measurement model.

Arduino documents a special GIGA behavior for an external AREF: a voltage
physically applied to AREF is selected automatically, without
`analogReference(EXTERNAL)`. That fact is **not** an invitation to experiment
with AREF in the first labs. An external reference must remain inside the
STM32's reference and supply limits, changes the valid input span, and also
matters to the DAC. Leave it alone until a later lesson supplies a separate
wiring and verification procedure.

Sources:

- [GIGA R1 WiFi user manual, operating conditions and analog/audio sections](https://docs.arduino.cc/resources/datasheets/ABX00063-datasheet.pdf)
- [STM32H747XI datasheet, ADC Table 98 and DAC Tables 101–102](https://docs.arduino.cc/resources/datasheets/stm32h747xi.pdf)
- [Arduino support: About the AREF pin](https://support.arduino.cc/hc/en-us/articles/360018922239-About-the-AREF-pin)

## Analog pin and software boundaries

“The silicon has an ADC channel,” “the board routes that channel,” and “this
software API accepts this pin” are separate claims.

| Pins | Conservative course use | Important qualification |
|---|---|---|
| A0–A7 | classic `analogRead()` inputs; these header pins also have digital mappings | one pin cannot be independently owned by analog and digital subsystems at the same time |
| A8–A11 | classic `analogRead()` inputs | the pinned GIGA core exposes these as `PureAnalogPin`; digital operations and `analogWrite()` are intentionally unavailable |
| A7 | classic ADC input when audio input is unused | the board documentation shows A7 shared with the microphone/audio-input path, so audio use creates a resource conflict |
| DAC0/DAC1 | reserve for true analog output lessons | they have MCU analog alternate functions, but the ordinary `analogRead()` documentation lists A0–A11; do not treat DAC pins as interchangeable ADC headers in beginner labs |

Lesson 08 uses the classic, synchronous `analogRead()` interface. In the pinned
ArduinoCore-mbed 4.6.0 implementation, A8–A11 work with classic
`analogRead()` even though they are analog-only objects. The separate
Arduino_AdvancedAnalog library provides buffered/DMA-oriented APIs and its
current documentation excludes A8–A11 from `AdvancedADC`. That is a library
support boundary, not proof that the ADC hardware disappeared.

The core's first classic read of a particular pin lazily constructs and retains
an Mbed `AnalogIn` object. Lesson 08 performs one named warm-up read before the
numbered observations so that one-time software setup is visible and separate.
The warm-up is not calibration and does not promise a more accurate next code.

Authoritative mappings and API sources:

- [Official GIGA R1 full pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)
- [Official Arduino `analogRead()` reference](https://docs.arduino.cc/language-reference/en/functions/analog-io/analogRead/)
- [ArduinoCore-mbed 4.6.0 GIGA pin declarations](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/variants/GIGA/pins_arduino.h)
- [ArduinoCore-mbed 4.6.0 analog implementation](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/cores/arduino/wiring_analog.cpp)
- [Arduino_AdvancedAnalog documentation](https://docs.arduino.cc/libraries/arduino_advancedanalog/)

## Using a meter or oscilloscope safely

Make or move every instrument connection with the GIGA unpowered.

For a digital multimeter:

- select DC voltage, not current, resistance, or continuity, before powering;
- connect the black/common lead to GIGA GND;
- touch the red lead only to the intended 0–3.3 V node;
- never place a meter in current mode directly across 3V3 and GND;
- return to an unpowered circuit before selecting resistance or continuity.

For a bench oscilloscope:

- first confirm that the probe and input range are suitable for 0–3.3 V;
- connect the probe ground clip only to GIGA GND;
- assume a bench-scope ground clip is protective-earth referenced unless the
  instrument manual explicitly states otherwise;
- never clip that ground to 3V3, A0, a PWM node, DAC0, 5 V, or VIN;
- do not defeat protective earth or improvise a floating scope;
- connect the probe tip after the ground clip, inspect the circuit, then power
  the board.

The USB-connected computer and a bench instrument may already share an earth
path. A ground clip on any node other than board GND can turn that path into a
short circuit. Power off before moving or removing either probe lead.

For a logic analyzer on D3, confirm its input accepts 3.3 V logic, connect its
ground to GIGA GND, and attach only a high-impedance analyzer input to the
signal. Do not connect analyzer VCC, pattern-generator, clock-output, or any
other driven channel to the board. A logic analyzer can establish edge timing
and duty but cannot characterize analog edge levels or DAC voltage.

## Later optional circuit — PWM LED on D3

Lesson 13 can be completed with waveform instrumentation alone. If a visible
load helps, add an ordinary low-current red or green LED only through its own
series resistor:

```text
GIGA D3 ---- 470 Ω–1 kΩ ---- LED anode |>| LED cathode ---- GIGA GND
```

Check the LED polarity while power is off. The longer lead is commonly the
anode, but the component datasheet or diode-test measurement is stronger
evidence than lead length. With a nominal red LED drop near 2 V, 470 Ω keeps a
nominal 3.3 V HIGH current below 3 mA; actual voltage and current must still be
measured rather than assumed. Never omit the resistor, connect the LED to 5 V,
or use D3 to drive a high-current load.

The LED is optional qualitative evidence. Human brightness perception cannot
establish PWM frequency, duty, edge levels, or timer behavior. A scope or logic
analyzer remains the instrument for Lesson 13's full waveform gate.

## Later circuit A — DAC0 looped into A1

This later comparison uses separate output and input pins:

```text
GIGA DAC0 ---- 1 kΩ ---- GIGA A1
GIGA GND ---------------- common measurement reference
```

Conditions for that experiment:

- disconnect power while wiring;
- leave the 3.5 mm audio jack unplugged because the board also routes the DAC
  channels to audio output circuitry;
- leave AREF at its default and attach no other source to A1 or DAC0;
- begin away from both rails because the buffered DAC is not specified as
  rail-to-rail;
- use the 1 kΩ series resistor as modest contention protection, not as a load
  whose voltage drop should be ignored under all fault conditions.

Arduino does not publish this exact loopback as a GIGA tutorial. It is a
**spec-derived inference**: the board exposes a true DAC output and a separate
ADC input, and the STM32 datasheet places their normal ranges inside the common
reference rails. The lesson using it must still compare the node with a meter
and must not call a successful loopback a DAC accuracy specification.

## Later circuit B — filtered PWM observed on A2

Use D3 as the beginner PWM source because it is explicitly marked PWM-capable
in the official pinout and Arduino `analogWrite()` table.

```text
GIGA D3 ---- 10 kΩ ----+---- GIGA A2
                       |
                     1 µF ceramic
                       |
GIGA GND --------------+---- common measurement reference
```

The 10 kΩ and 1 µF components make a first-order low-pass filter with nominal
time constant `RC = 10 ms` and cutoff near 15.9 Hz. With the pinned core's
ordinary 500 Hz PWM, the node can approach a duty-dependent average while
retaining ripple and transition delay. It is still filtered digital switching,
not a true DAC. Component tolerances, PWM high level, load, and ADC/reference
errors all affect the result.

For scope observation, put the probe ground on GIGA GND. Compare the probe tip
at D3 with the filtered node in separate or properly grounded channels. Do not
attach DAC0 to the RC node during this experiment.

Sources:

- [Official Arduino `analogWrite()` reference and GIGA PWM table](https://docs.arduino.cc/language-reference/en/functions/analog-io/analogWrite/)
- [Pinned core implementation: 2 ms PWM period and DAC selection](https://github.com/arduino/ArduinoCore-mbed/blob/4.6.0/cores/arduino/wiring_analog.cpp)

## Lesson 15 — simultaneous input and separate outputs

The integrated console keeps three functional nodes separate:

```text
pot wiper ---- 1 kΩ ---- A0          input only

D3 -------------------- probe CH1    PWM output only
DAC0/A12 -------------- probe CH2    DAC output only
GIGA GND -------------- both probe grounds
```

Never connect D3 to DAC0/A12: both pins are driven outputs. Do not connect
either output to A0. Keep the audio jack unplugged and leave DAC0 unloaded
apart from a high-impedance meter/scope. The optional PWM LED changes the D3
load and is omitted for the cleanest two-channel comparison.

Make every connection while all power is removed. If only one scope channel or
one meter is available, measure the nodes sequentially and record that the two
waveforms were not captured at the same instant. Shared command codes express
software intent; only separate instrument observations reveal that D3 switches
in time while DAC0 produces an analog level.

## Published ambiguities retained as constraints

Official material is not perfectly self-consistent:

- the board manual summary says 14 analog inputs, while the ordinary
  `analogRead()` reference names A0–A11; this course uses A0–A11 as documented
  inputs and keeps DAC0/DAC1 for output;
- the board manual summary says 13 PWM-capable I/O, while the pinout and
  `analogWrite()` reference explicitly list D2–D13, which is twelve pins; this
  course uses the explicit list and starts with D3;
- the GIGA `analogRead()` reference documents output resolution through 16
  bits, but nominal output width is not effective accuracy; Lesson 08 chooses
  an explicit 12-bit code contract and tests its 0–4095 range;
- classic-core pin support and Arduino_AdvancedAnalog pin support can change in
  different releases.

Record the board package and library versions with every experiment. The
course baseline is `arduino:mbed_giga@4.6.0`; a later release should be
recompiled and physically checked rather than assumed identical.

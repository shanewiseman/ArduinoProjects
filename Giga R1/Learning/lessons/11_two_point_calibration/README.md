# Lesson 11 — Two-point calibration

## Main question

How can two measured code/voltage pairs define an explicit conversion, and
what can that conversion still not prove?

The ADC returns codes. A nominal reference assumption can estimate volts, but
it is not calibration. This lesson's one new primary concern is a validated
two-point affine mapping from a trusted code to microvolts.

## Hardware and prerequisites

- complete Lessons 08–10;
- keep the potentiometer circuit from the
  [Stage 2 hardware guide](../../docs/stage-2-hardware.md);
- use a DMM whose range/resolution you record; and
- retain the fixed-batch evidence from Lesson 09.

Do not apply an external reference in this lesson. Leave AREF unconnected and
use the board's default analog-reference arrangement. Keep A0 between GND and
3.3 V.

## Predict before running

1. Why should the two calibration points be separated and away from uncertain
   endpoint behavior?
2. If a raw code is below both calibration points, should the model silently
   extrapolate?
3. Can the same two records both fit the model and independently validate it?
4. Does calibration reduce sample-to-sample spread or create extra effective
   ADC bits?
5. What happens if the code points or voltage points are reversed?

Write the predictions before collecting calibration data.

## Evidence collection protocol

Use Lesson 09 rather than a single convenient reading to obtain each code:

1. Power off before inspecting or changing wiring.
2. Reconnect the Stage 2 potentiometer circuit and power the board.
3. Set the wiper near 10–20% of travel, not mechanically against a rail.
4. Measure A0-to-GND voltage with the DMM and record it in microvolts.
5. Without moving the control, run a 256-sample batch and record its mean code.
6. Repeat near 80–90% for the high point.
7. Round each batch mean to the nearest integer code and record that rounding
   decision.
8. Collect at least three different **held-out** voltage/code pairs for
   validation. Do not refit the calibration to those points.

Also record DMM model, range, displayed resolution, stated accuracy if known,
board-package version, power source, and whether USB/instruments changed. A DMM
display is evidence with uncertainty, not exact truth.

## Architecture

```text
physical voltage -> A0 -> signed analogRead result -> ADC validator
                                                       |
                                                       v
                                                  trusted code
                                                   /       \
                                                  /         \
                                  nominal endpoints     measured pair
                                          |                  |
                                          v                  v
                                  nominal estimate    calibration policy
                                                             |
                                             value + clamp/config status
                                                             |
                                                       serial evidence
```

The hardware adapter owns A0. The ADC validator owns the signed failure
boundary. `LinearCalibration` owns only four recorded numbers and their
mathematical relationship. It does not touch pins, clocks, Serial, or mutable
global state.

## The affine equation

For code `C` between increasing calibration codes `C_low` and `C_high`:

```text
V = V_low + round((C - C_low) * (V_high - V_low)
                  / (C_high - C_low))
```

Voltages are stored in integer microvolts. Multiplication uses signed 64-bit
intermediate arithmetic; division rounds to nearest with half values upward.
The output fits a signed 32-bit microvolt value under the validated nonnegative
configuration contract.

The model deliberately accepts only a monotonic-increasing voltage sensor:

- `C_high` must be greater than `C_low`;
- `V_high` must be greater than `V_low`; and
- both voltage values must be nonnegative.

Other sensors can be decreasing or bipolar, but expanding the model should be
an explicit later requirement rather than accidental arithmetic.

## Outside-range and failure policy

| Condition | Result |
|---|---|
| code equals either fit point | exact endpoint, status `CALIBRATED` |
| code below `C_low` | use low endpoint, status `CLAMPED_LOW` |
| code above `C_high` | use high endpoint, status `CLAMPED_HIGH` |
| provenance is still the nominal placeholder | no calibrated value, status `NOT_MEASURED` |
| invalid calibration record | no converted value, status `INVALID_CALIBRATION` |
| invalid ADC reading | do not call the calibration; preserve ADC error status |

Clamping is conservative and observable. It avoids presenting unsupported
linear extrapolation as a measurement. A clamp count is evidence that the
chosen fit span does not cover the workload.

Invalid calibration does not fall back silently to nominal conversion. The
sketch may still print a separately named `nominal_uv` comparison, but
`calibrated_uv` remains `NA` until the measured configuration is valid.

## Checked-in configuration is intentionally not measured

The sketch ships with:

```cpp
constexpr CalibrationProvenance ACTIVE_PROVENANCE =
    CalibrationProvenance::NominalPlaceholder;
constexpr LinearCalibration ACTIVE_CALIBRATION{0, 4095, 0, 3300000};
```

That is a nominal endpoint model included so the code compiles before your
experiment. `nominal_uv` remains available as an explicitly named comparison,
but `calibrated_uv` is `NA`, `calibration_status` is `NOT_MEASURED`, and
provenance is `NOMINAL_PLACEHOLDER`.

After collecting the two fit records:

1. replace all four values with your rounded mean codes and measured
   microvolts;
2. change `ACTIVE_PROVENANCE` to `CalibrationProvenance::Measured`;
3. rebuild and preserve the configuration line; and
4. evaluate the unchanged calibration against the held-out points.

The provenance enum is not a cryptographic guarantee. It forces a visible
learner decision instead of letting nominal constants quietly acquire a
“calibrated” label.

The pure `applyProvenanceCalibration()` gate keeps two independent questions
separate: are the four numbers mathematically valid, and have they been
declared as measured evidence? Host tests cover the nominal, measured-valid,
measured-invalid, clamp, and corrupt-provenance branches.

## Serial interface and records

The sketch handles at most one command byte per loop pass:

| Command | Effect |
|---|---|
| `s` | acquire and report one validated sample |
| `c` | repeat calibration configuration and validation |
| `?` | print help |
| CR/LF | ignore |
| anything else | reject and count; no measurement/configuration change |

The sample schema is:

```text
SAMPLE,sequence,raw_api_result,raw_code,adc_status,nominal_uv,calibrated_uv,calibration_status,provenance
```

`raw_api_result` preserves the signed Arduino return for diagnosis; `raw_code`
is present only after validation. Invalid fields are printed as `NA`, not as
plausible zero measurements. Setup
performs and labels one warm-up conversion before accepting commands because
the pinned core lazily creates its ADC wrapper on first use.

## Run native tests first

```sh
make -C "Giga R1/Learning" test-calibration
```

The tests cover validation order, both exact endpoints, an exact midpoint,
round-to-nearest boundaries, explicit low/high clamps, deterministic invalid
results, monotonicity, the largest supported 64-bit intermediate case, and the
provenance gate.

## Build and run on the board

Compile this sketch directly against the pinned target:

```sh
arduino-cli compile --warnings all --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/11_two_point_calibration"
```

The aggregate `make -C "Giga R1/Learning" compile` command checks every implemented
lesson. Upload with Arduino IDE or the explicit CLI procedure in
[toolchain setup](../../docs/setup.md), then open Serial Monitor at 115200 baud.
Preserve the warm-up, configuration, both calibration records, provenance, and
CSV header before requesting samples. A successful compile/upload does not
validate the entered fit points or the physical circuit.

## Expected evidence

Fill this table with held-out observations; do not use the two fit points as
validation rows:

| DMM µV | mean code | nominal µV | calibrated µV | nominal error µV | calibrated error µV |
|---:|---:|---:|---:|---:|---:|
| | | | | | |
| | | | | | |
| | | | | | |

For a row, define signed error explicitly, for example:

```text
error = reported value - DMM value
```

Record both signed error and largest absolute held-out error. Three points are
still finite evidence, not a guarantee over temperature, time, source
impedance, reference variation, or the full input range.

Lesson 09 supplies the batch mean for every fit and held-out row. Round that
mean using the documented rule, then evaluate the equation or encode the
rounded code as a host-test case. Lesson 11's `s` command demonstrates online
mapping and clamp behavior for one current sample; it does not generate the
batch-mean table by itself.

## Code tour

| Component | Responsibility |
|---|---|
| `validateCalibration()` | reject unsupported code/voltage ordering and negative voltage records |
| `applyCalibration()` | clamp, interpolate with bounded integer arithmetic, and return explicit status |
| `applyProvenanceCalibration()` | refuse to label a nominal placeholder as measured calibrated output |
| `readValidatedSample()` | isolate the signed Arduino ADC result before conversion |
| `printConfiguration()` | expose every coefficient and provenance choice |
| `printSample()` | keep raw, nominal, and calibrated meanings separate |
| `serviceOneCommand()` | bound and route the one-byte interface |

`linear_calibration.cpp` is the production code compiled both for the board and
for host tests. The arithmetic is visible rather than delegated to `map()`,
whose integer truncation, extrapolation, and overflow assumptions would hide
the policy under study.

## Diagnose by layer

| Observation | Likely layer | First safe check |
|---|---|---|
| `READ_ERROR` or `OUT_OF_RANGE` | ADC adapter/boundary | return to Lesson 08 before changing calibration |
| `NOT_MEASURED` | provenance gate | preserve the nominal comparison; enter measured records before changing the enum |
| `INVALID_CALIBRATION` | configuration | compare the four printed points and named fault |
| frequent clamp status | workload outside fit span | preserve counts; choose wider fit points only with new evidence |
| nominal and active output identical | default/unmodified configuration | check `provenance` and the four constants |
| error is small at fit points but large elsewhere | validation/model mismatch | use held-out points; inspect nonlinearity/reference/source effects |
| readings wander while DMM seems stable | acquisition/noise/coupling | return to Lesson 09 statistics; calibration is not a filter |
| plausible result with disconnected wiper | electrical trust | power off, inspect wiring; an open ADC can still be in numeric range |

## Exercises

1. **Your calibration:** enter two measured pairs test-first, then evaluate the
   held-out table without refitting.
2. **Reversal:** swap the code records and identify the exact host/runtime
   failure before restoring them.
3. **Clamp:** place the potentiometer outside each fit point and explain why the
   endpoint value is accompanied by a clamp status.
4. **Truncation:** temporarily remove the rounding term in a test branch and
   find inputs where the result differs by one microvolt.
5. **One point:** implement a zero-offset scale in a test only. Explain the
   assumption it makes compared with two-point calibration.
6. **Units:** convert the public output to millivolts while retaining
   microvolts internally. Prove that labels and rounding remain honest.

## Completion gate

Before continuing, you can:

- derive the affine equation and explain every stored field;
- distinguish nominal conversion, calibration fit, and independent
  validation;
- show two fit records plus at least three held-out records with measurement
  context;
- report offset/gain correction, clamp counts, signed residuals, and maximum
  observed absolute residual;
- explain the 64-bit intermediate and rounding policy;
- demonstrate and restore one invalid-configuration fault;
- explain why calibration neither removes noise nor manufactures resolution;
  and
- make one test-first policy change without replacing the module.

Next: [Lesson 12 — Stateful digital filtering](../12_stateful_filtering/README.md).

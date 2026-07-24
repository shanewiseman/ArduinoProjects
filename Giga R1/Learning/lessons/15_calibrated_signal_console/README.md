# Lesson 15 — Calibrated signal console

## Main question

How do independently understood acquisition, timing, calibration, filtering,
normalization, and output policies become one system without losing their
boundaries?

This lesson adds one primary concern: **orchestration and failure
propagation**. It does not introduce interrupts, threads, DMA, feedback
control, or a new filter. The small normalization bridge is explicit and
host-tested; every other policy comes from Lessons 08–14.

## Prerequisites and hardware

Complete Lessons 08–14, including their prediction and physical evidence
gates. Read the [Stage 2 hardware guide](../../docs/stage-2-hardware.md) again
before combining circuits.

With power disconnected:

1. connect the 10 kOhm potentiometer across 3V3 and GND;
2. connect its wiper through 1 kOhm to A0;
3. reserve D3 as the PWM measurement node;
4. reserve DAC0/A12 as the DAC measurement node; and
5. connect instrument grounds to GIGA GND.

Keep **D3 and DAC0/A12 electrically separate**. They are two driven outputs,
not two ends of one wire. Do not connect either output to A0. Keep the audio
jack unplugged and do not attach an LED or other load to DAC0. A two-channel
scope can observe both nodes relative to the same GND. If measuring one at a
time, preserve that limitation in the evidence record.

The board's analog and GPIO domain is 3.3 V. Leave AREF unconnected. Check
probe attenuation, voltage rating, and ground arrangement before powering the
board.

## Predict before running

Write answers before uploading:

1. At a midscale input, can identical 12-bit PWM and DAC command codes imply
   identical physical waveforms?
2. If one ADC call is rejected, should the filter advance as though a sample
   existed?
3. Which state should change when reporting changes from every sample to every
   tenth sample?
4. If calibration configuration is corrupt, is retaining the previous output
   an adequate response for this unloaded lab?
5. Does resetting the filter also restart the sampling clock?
6. Which evidence distinguishes a nominal endpoint conversion from a measured
   calibration?

## System architecture

```text
low 32 bits of micros()
          |
          v
anchored schedule policy ---- skipped-slot evidence
          |
          | at most one real acquisition
          v
A0 adapter -> signed ADC validator
          |
          v
   signal pipeline transaction
          |
          +-- invalid observation ---> hold prior output; no filter update
          |
          +-- internal/config fault -> latch fault; force both codes to zero
          |
          `-- accepted
                |
                v
          two-point conversion
                |
                v
          one-pole filter state
                |
                v
       calibrated span -> 0..1000 intent
                |
          +-----+------+
          |            |
          v            v
    12-bit code   12-bit code
       D3 PWM       DAC0/A12
     adapter          adapter
          \            /
           `-- one CSV observation
```

The pure `SignalPipelineModel` owns no pins and performs no Serial I/O. It
receives one `ValidatedAdcSample`, computes a complete next model, and returns
an output action. The sketch then commits that action to hardware. This is a
**pure-policy transaction boundary**: policy decides first; adapters mutate
peripherals second. It is not a hardware-atomic transaction. The PWM and DAC
`analogWrite()` calls occur sequentially, return no acknowledgement, are not
simultaneous, and cannot be rolled back by this API. Scope timing and physical
levels remain separate evidence.

## Ownership table

| Resource/state | Sole owner | Rule |
|---|---|---|
| A0 and ADC call | `readValidatedSample()` | one call only after a schedule decision |
| ADC read resolution | `setup()` | set once to 12 bits before warm-up |
| sampling phase/misses | `SampleScheduleModel` | newest-due-slot policy from Lesson 10 |
| calibration record | `SignalPipelineModel` | copied and revalidated before use |
| filter history | pipeline's `OnePoleFilterModel` | advances only on accepted calibrated values |
| normalized intent | pipeline transaction | 0..1000 permille, independent of pin type |
| output write resolution | `configureOutputsAtZero()` | process-global setting, set once to 12 bits |
| D3 | PWM adapter | receives only the committed PWM code |
| DAC0/A12 | DAC adapter | receives only the committed DAC code |
| reporting mode | command adapter | changes row selection, never acquisition cadence |
| presentation | Serial adapter | reads completed decisions; owns no numeric policy |

Neither `analogReadResolution(12)` nor `analogWriteResolution(12)` proves 12
accurate bits. In the pinned core they are process-global presentation/scaling
settings. The sketch makes each setting's single owner visible.

## The pipeline transaction

For one due sample, `processSignalSample()` produces exactly one of three
actions:

| Condition | Pipeline status | Output action | Filter behavior |
|---|---|---|---|
| valid ADC, valid configuration, all arithmetic succeeds | `APPLIED` | `APPLY_NEW` to both adapters | advance once |
| ordinary ADC `READ_ERROR`, `OUT_OF_RANGE`, or invalid-resolution observation | `INPUT_REJECTED` | `HOLD_PREVIOUS` | do not advance |
| contradictory trusted input, corrupt state/configuration, filter or mapping failure | `FAULTED` | `FORCE_SAFE_ZERO` | latch first fault |

Holding the previous output after one bad observation is a declared teaching
policy, not a universal control-system answer. A heater, motor, or medical
actuator may need freshness timeouts, redundant sensing, interlocks, or an
immediate shutdown. Those requirements are absent from this unloaded signal
lab.

Likewise, “force zero” means command code zero to both adapters. It is a
defined fallback for this unloaded circuit, not proof of a generally safe
physical state. DAC code zero need not measure exactly 0 V.

A terminal schedule-model fault is an orchestration fault rather than a sensor
dropout. The sketch commands both outputs to zero, reports
`schedule_fault_output_override=1`, and requires restart; otherwise a stopped
sampling clock could leave an indefinitely stale actuator command.

## Calibration provenance

The checked-in record is deliberately labeled:

```cpp
CalibrationProvenance::NominalPlaceholder
LinearCalibration{0, 4095, 0, 3300000}
```

It lets the complete architecture run before your measured fit is copied in,
but its rows say `NOMINAL_PLACEHOLDER`. Do not call them calibrated evidence.

After completing Lesson 11:

1. copy its measured low/high codes and microvolt records into
   `ACTIVE_CALIBRATION`;
2. change the enum value to `Measured`;
3. rebuild and capture the printed configuration; and
4. retain the Lesson 11 held-out validation record beside this run.

The enum is a visible human assertion, not cryptographic provenance. The
numeric validators can prove ordering, representability, and that both fit
codes lie inside the configured 12-bit ADC range; they cannot prove that a
person actually measured the values.

## Normalization bridge

Calibration and filtering operate in microvolts. Output adapters operate in
codes. The bridge first expresses the filtered value relative to the
calibration's physical span:

```text
permille = round((filtered_uv - low_uv) * 1000
                 / (high_uv - low_uv))
```

The helper validates the calibration again, rejects nonfinite input, clamps
outside values visibly, and rounds exact half-permille values upward. The
generic Lesson 13 mapper then converts that single normalized intent to each
adapter's maximum code.

Both outputs currently use maximum 4095, so their command codes match. Their
physics do not:

- D3 represents the intent through switched HIGH/LOW time; and
- DAC0/A12 represents it through a buffered analog level with load, endpoint,
  offset, gain, and accuracy limitations.

The shared code proves common software intent, not equal voltage at every
instant.

## Timing and observer modes

The anchored schedule requests one acquisition every 20,000 us. If service is
late, older due slots are counted and only the newest due slot receives one
real acquisition. No samples or filter updates are fabricated.

`service_duration_us` spans schedule service, ADC conversion, validation,
pipeline work, and any output writes. It stops before CSV formatting. Serial
cost can still make a later service late.

The reporting commands are an experiment in observer effect:

| Command | Effect |
|---|---|
| `v` | report every successful sample |
| `q` | report every tenth successful sample |
| `s` | print schedule, pipeline, filter, output, and suppression state |
| `r` | reset valid pipeline/filter state and command both outputs to zero; schedule phase continues |
| `w` | reset only the observer-comparison window; schedule, pipeline, and outputs continue |
| `?` | help |
| CR/LF | ignored |
| anything else | reject and count; no pipeline/output change |

Bad-input and fault rows are always reported. The `q` selection uses the
pipeline's accepted-input count, so a rejected observation does not shift the
meaning of “every tenth success.” In reduced mode, absent success rows are
counted as suppressed; they are not missing acquisitions.

The status line contains an explicit comparison window: elapsed time,
attempts, successes, printed successes, forced error/fault rows, suppressed
successes, missed slots, maximum lateness, and maximum service duration. Send
`w` immediately before each equal-duration `v` or `q` run, then send `s` at the
end. These maxima include suppressed samples. Window diagnostics saturate;
schedule/pipeline counters retain their separately documented behavior. Do not
assume reduced printing eliminates all USB/Serial effects.

Reset scope is deliberately narrower than “restart the system.” `r` clears
pipeline attempts/accepted/rejected counts, filter history and filter counts,
last normalized intent/codes, and therefore the accepted-success phase used by
`q`. It commands both outputs to zero. It does **not** reset the schedule phase
or schedule counters, observer-window diagnostics, lifetime suppressed-row
count, or rejected-command count. Use `w` separately when beginning a timing
comparison. Neither command clears a latched schedule or pipeline fault.

## CSV contract

The fixed header is:

```text
SAMPLE,sequence,scheduled_us,service_start_us,service_duration_us,lateness_us,missed_slots,total_missed_slots,raw_api_result,raw_code,adc_status,calibrated_uv,calibration_status,filtered_uv,permille,pwm_code,dac_code,normalization_status,pipeline_status,pipeline_fault,output_action,calibration_provenance
```

Important distinctions:

- `raw_api_result` remains signed so `-1` cannot become a plausible unsigned
  measurement;
- `raw_code` appears only after ADC validation;
- `calibrated_uv` is the current accepted conversion, while `filtered_uv` has
  memory;
- `calibration_status=CALIBRATED` says the affine math applied without a
  clamp; only `calibration_provenance=MEASURED` makes it measured calibration
  evidence;
- `permille` is the hardware-independent output request;
- `pwm_code` and `dac_code` are adapter commands, not measured volts;
- `pipeline_fault` keeps the named latched reason inside CSV evidence instead
  of relying only on a one-shot diagnostic line;
- on `HOLD_PREVIOUS`, measurement fields are `NA` but the last output intent
  remains visible; and
- provenance stays attached to every row.

Floating filter output is printed to 0.1 microvolt for presentation. That
decimal does not claim matching ADC, reference, calibration, or DAC accuracy.

## Run the host tests

From the repository root:

```sh
make -C "Giga R1/Learning" test-signal-console
```

The tests execute production pipeline code and cover:

- configuration validation for calibration ordering, configured ADC range,
  filter, PWM maximum, and DAC maximum;
- both physical-span endpoints feeding two different output maxima;
- a known one-pole step response and both code-rounding paths;
- calibration clamp visibility;
- bad-ADC hold behavior with unchanged filter/output state;
- contradictory validator state and corrupt-model safe-zero faults;
- fault latching and reset refusal;
- valid reset semantics;
- normalization rounding, clamping, invalid configuration, and nonfinite
  input;
- modulo diagnostic-counter wrap; and
- stable diagnostic names.

The scheduler, ADC boundary, calibration, filter, and generic output mapper
retain their earlier focused tests. Copy checks ensure their production source
does not silently drift between lessons. In particular, the copied scheduler
accepts only `Waiting`/`None` or `Fault`/a real named fault and latches
`InvalidState` for a corrupt pairing.

## Code tour

| Component | Responsibility |
|---|---|
| `adc_sample.*` | signed ADC result to trusted-code boundary from Lesson 08 |
| `sample_schedule.*` | anchored due/skip/fault decision from Lesson 10 |
| `linear_calibration.*` | validated clamp/interpolation policy from Lesson 11 |
| `one_pole_filter.*` | stateful accepted-input recurrence from Lesson 12 |
| `output_mapping.*` | normalized intent to adapter code from Lesson 13 |
| `signal_pipeline.*` | pure composition invariants, hold/apply/fault transaction, reset scope |
| `readValidatedSample()` | sole A0 acquisition adapter |
| `commitOutputAction()` / `commandBothOutputsZero()` | sole D3/DAC0 commit adapters; sequential, not atomic |
| `handleScheduleFaultOnce()` | orchestration override for a terminal sampling-clock fault |
| `serviceOneCommand()` | reporting-mode, status, reset, and window commands |
| `loop()` | service schedule, execute one policy transaction, commit, measure, then present |
| `host_tests/signal_pipeline_tests.cpp` | production composition paths, relational corruption, reset, numerics, counters |

The copied files remain lesson-local so the entire build is inspectable. The
Makefile rejects drift; Lesson 16 extracts these policies into a shared
dependency only after you can defend this structure.

## Build and run

Compile every lesson first:

```sh
make -C "Giga R1/Learning" verify
```

Then upload `15_calibrated_signal_console.ino` and monitor at 115200 baud.
Preserve the `CONFIG`, `CALIBRATION`, warm-up, and CSV header lines.

Run this evidence sequence:

1. With the potentiometer near its low end, send `v`, then `w`, and run for at
   least 30 seconds.
2. Move to roughly midspan, wait for the filter response, and capture D3 and
   DAC0/A12 without electrically connecting them.
3. Move near the high end and repeat.
4. Record `s`, switch to `q`, send `w`, and repeat the same duration/workload.
5. Record `s` again and compare service/lateness/miss evidence.
6. Send an invalid byte and show that neither output command changed.
7. Send `r`; show immediate commanded zero, retained sampling phase, and a new
   first-sample filter initialization.

Suggested measurement record:

| Input point | filtered µV | permille | PWM code | PWM period/duty | DAC code | measured DAC V | provenance |
|---|---:|---:|---:|---|---:|---:|---|
| low | | | | | | | |
| middle | | | | | | | |
| high | | | | | | | |

Suggested observer record:

| Mode | window elapsed | attempts | successes | printed successes | forced rows | suppressed successes | missed slots | max lateness | max service duration |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| `v` | | | | | | 0 expected | | | |
| `q` | | | | | | | | | |

An example row in the README would be fabricated evidence, so none is
provided. Capture the actual board, core, instrument, load, and uncertainty.

## Diagnose by boundary

| Observation | Boundary to inspect first | Safe check |
|---|---|---|
| no startup text | USB/upload | return to Lesson 00; verify port and 115200 baud |
| `READ_ERROR` | ADC adapter | confirm the `A0` symbol and wiring before changing policy |
| frequent calibration clamps | fit/workload | preserve counts; compare input range with recorded fit points |
| filter responds too slowly | filter requirement | compute the expected sample-domain response before changing alpha |
| rows disappear in `q` | presentation | compare sequence and `suppressed_rows`; acquisition should continue |
| code changes but D3 is flat | PWM adapter/measurement | verify D3 probe, ground, target, then revisit Lesson 13 |
| DAC level disagrees with PWM average | physical output models | compare load, endpoints, instrument method, and Lesson 14 evidence |
| `PIPELINE_FAULT` | pure model/config | preserve named fault; outputs stay commanded zero; reset will not hide it |
| `SCHEDULE_FAULT` | time model | preserve named fault; the orchestration adapter commands both outputs zero and requires restart |

An in-range ADC code cannot prove that the potentiometer is connected. A
successful `analogWrite()` call returns no measured output evidence. Diagnose
from physical circuit inward rather than tuning arithmetic until a plausible
number appears.

## Exercises

1. **Trace one row:** choose one accepted row and annotate the owner, units,
   validation, and state mutation at every column.
2. **Observer effect:** predict whether `q` changes missed slots, run equal
   intervals, and explain why one finite comparison is not a guarantee.
3. **Output asymmetry:** change only the pure test to use an 8-bit PWM maximum
   and 12-bit DAC maximum. Derive both midpoint codes before running it.
4. **Bad sample policy:** test-first, change one rejected ADC observation from
   hold to force-zero. Explain which application requirement would justify it.
5. **Freshness requirement:** add a pure consecutive-rejection limit that
   faults after a chosen count. Define reset and counter-wrap behavior first.
6. **Filter placement:** in a test branch, normalize before filtering. State
   the unit and quantization differences, then restore the checked-in order.
7. **Calibration fault:** reverse two configuration points, predict the startup
   fault and zero-code behavior, observe it, then restore the valid record.
8. **Requirement change:** add a second report divisor without modifying the
   scheduler or pipeline. Show why presentation does not own sample time.

## Completion gate

Stage 2 is complete only when you can:

- draw the full ownership/data-flow diagram without reading the sketch;
- explain why a schedule slot, ADC observation, filtered estimate, output
  intent, output code, and physical waveform are different things;
- trace accepted, rejected-input, and internal-fault transactions and identify
  exactly which states change;
- show that rejected ADC input does not advance filter history or fabricate a
  measurement;
- show why both output codes can match while PWM and DAC waveforms differ;
- provide measured low/middle/high PWM and DAC evidence with instrument and
  uncertainty context;
- distinguish the checked-in nominal placeholder from your measured
  calibration and its held-out validation;
- compare verbose/reduced observer runs using equal durations and explicit
  reset-window counts and whole-window timing maxima;
- trigger one named configuration fault, observe commanded zero and reset
  refusal, then restore and re-verify;
- make one test-first policy change without replacing the pipeline; and
- name at least one real actuator for which this lab's hold/zero policies would
  be inadequate without a hazard analysis.

Next: preserve the Stage 2 evidence record, then continue to
[Lesson 16 — Reusable signal core](../16_reusable_signal_core/README.md).

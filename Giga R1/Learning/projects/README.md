# Integrated projects

Projects combine mechanisms that were first isolated in lessons. A project may
reuse code only after that code's timing, ownership, and failure contracts have
been explained and exercised.

Progression:

1. [responsive traffic-light controller](../lessons/05_traffic_light_fsm/README.md)
   — first explicit finite-state controller;
2. [measured traffic controller](../lessons/07_measured_loop_budget/README.md)
   — short/long semantic input plus a declared cooperative service budget;
3. [calibrated signal console](../lessons/15_calibrated_signal_console/README.md)
   — scheduled ADC validation, calibration, filtering, and two output adapters
   composed through a tested transaction policy;
4. [layered signal firmware](../lessons/18_layered_signal_firmware/README.md)
   — the same signal behavior separated into reusable core, injected
   application, and explicit GIGA adapters;
5. proposed modular sensor hub;
6. proposed buffered waveform recorder;
7. proposed local-first telemetry node;
8. proposed dual-core condition monitor; and
9. proposed networked data-acquisition capstone.

Items 1–4 are implemented learning integrations. Items 5–9 are future scope,
not existing projects. Their proposed requirements and gates are recorded in
the [Stages 4–11 scope handoff](../docs/future-stages-4-11-scope.md); see the
[roadmap](../docs/roadmap.md) for the shorter dependency view.

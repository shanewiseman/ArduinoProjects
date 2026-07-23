# Learning contract

Every example in this track must make the implementation easier to understand,
not merely easier to copy.

## What every lesson contains

1. **One main question.** A lesson introduces one primary source of complexity.
2. **Prerequisites and hardware.** Nothing important is implied.
3. **A prediction prompt.** Decide what should happen before running the code.
4. **An architecture view.** Show control flow, data flow, state ownership, and
   relevant timing.
5. **A code tour.** Explain why each function exists and what it owns.
6. **Expected evidence.** LED behavior, serial output, measurements, or a trace.
7. **Failure diagnosis.** Distinguish likely tool, code, electrical, and timing
   failures.
8. **Exercises.** Change the implementation rather than replacing it wholesale.
9. **A completion gate.** Explain the design in your own words and demonstrate
   a modification.

Larger lessons will also add host-side tests, hardware smoke tests, recorded
measurements, and architecture decision records.

## Questions the implementation must answer

For each component, be able to answer:

- Where does its state live, and who may change it?
- What initiates work: polling, a timer check, an event, an interrupt, DMA, or a
  thread?
- Which operations can block, allocate memory, copy data, or touch hardware?
- Who owns each pin, peripheral, buffer, and communication channel?
- What happens when input is absent, late, malformed, or faster than processing?
- How is failure made visible?
- What would need to change at ten times the input rate or system size?

If an important library is introduced, its public call is not the end of the
explanation. The lesson will identify the layer it replaces, its ownership and
timing contract, and at least one path into the library or core source.

## Code progression

The examples deliberately evolve through these forms:

```text
linear sketch
    -> explicit nonblocking state
    -> input / policy / output separation
    -> testable pure logic plus hardware adapters
    -> event queues and bounded concurrency
    -> measured RTOS, DMA, networking, and dual-core designs
```

Early single-file sketches are not presented as the final architecture. They
are small enough to expose the execution model. Refactoring happens only after
there is a concrete coupling, testing, timing, or ownership problem to solve.

## Embedded C++ rules used here

- Prefer fixed-size, statically owned state for long-lived firmware objects.
- Use fixed-width integers when width matters to storage, protocols, or limits.
- Give quantities units in names.
- Use unsigned subtraction for rollover-safe `millis()`/`micros()` elapsed time.
- Keep interrupt handlers short and defer normal work.
- Avoid `String` and unbounded dynamic allocation in persistent/hot paths until
  their cost and failure policy are intentionally studied.
- Make impossible states harder to express with enums and narrow interfaces.
- Count drops, retries, timeouts, and overflows rather than hiding them.

These are engineering defaults, not rituals. A later measurement may justify a
different choice, and that justification should be recorded.

## Completion rubric

A lesson is complete when you can:

- predict its normal behavior and one failure behavior;
- draw its data/control flow without looking at the diagram;
- identify all long-lived state and blocking boundaries;
- explain its electrical and timing assumptions;
- make a requested change without asking for a replacement implementation; and
- diagnose an intentionally introduced fault using observations.

The point is transferable reasoning. A successful upload by itself is only the
first check.

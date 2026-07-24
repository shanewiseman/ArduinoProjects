# Transparent implementation request template

Use or adapt this when requesting a future lesson or project. It encodes the
same constraints as this track so generated code remains a learning artifact.

```text
Target: Arduino GIGA R1 WiFi
Toolchain/core version: [record exact version]
Current lesson/project: [name]
Concepts I already understand: [list]
New concept to introduce: [one primary concept]
Available hardware/test equipment: [list]
Behavior I want: [observable requirements]
Constraints: [timing, memory, power, protocol, safety]

Develop this as a checkpointed learning implementation.

Before code:
1. State assumptions and unresolved hardware facts.
2. Draw control/data flow and any state transitions.
3. List state, pin, peripheral, buffer, and task ownership.
4. Identify blocking, allocation, interrupt/DMA, and failure boundaries.
5. Give a small timing/memory/bandwidth budget where relevant.

For the implementation:
1. Introduce only one primary source of complexity.
2. Start with the smallest version that exposes the mechanism.
3. Explain why every abstraction exists and what simpler code it replaces.
4. Keep hardware access separate from application policy when that distinction
   has become useful.
5. Do not hide behavior in a library without explaining its timing, ownership,
   allocation, and error contract and tracing one relevant source path.
6. Use bounded waits/buffers and observable timeout/drop/error counters.

For verification:
1. Give exact build/upload steps and expected evidence.
2. Separate compile evidence from physical-board evidence.
3. Include one guided change, one prediction, and one fault injection.
4. Define a completion gate requiring me to explain and modify the design.
5. Say what has not been tested or measured.

Do not replace an existing understood implementation wholesale. Show the
smallest diff and explain the architectural reason for it.
```

## Review request for existing firmware

```text
Review this firmware without rewriting it first. Trace one complete input-to-
output path. Inventory all long-lived state and its owners; pins/peripherals;
blocking calls; allocations/copies; ISR, DMA, task, and core boundaries; timing
assumptions; and every unbounded or silent failure path. Separate correctness
bugs from scalability concerns. Propose the smallest ordered refactors, and for
each one state the concrete failure, test, or measurement that justifies it.
```

The template is intentionally demanding about evidence. Delete irrelevant
sections for a tiny lesson rather than filling them with invented complexity.

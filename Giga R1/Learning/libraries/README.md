# Course libraries

Reusable components will appear here only after a lesson demonstrates why the
abstraction is needed. Moving code into a library must not hide its behavior.

Every course library will document:

- its responsibility and dependency direction;
- state, buffer, pin, and peripheral ownership;
- blocking, allocation, interrupt, and DMA behavior;
- input limits, timeouts, and failure results;
- host-test seams and hardware validation; and
- the simpler lesson implementation from which it evolved.

Stage 3 now contains two deliberately separate libraries:

| Library | Responsibility | May depend on |
|---|---|---|
| [GigaSignalCore](GigaSignalCore/src/GigaSignalCore.h) | ADC validation, schedule, calibration, filter, mapping, and pure pipeline policy | C++ standard headers only |
| [GigaSignalApplication](GigaSignalApplication/src/GigaSignalApplication.h) | one-step orchestration over injected clock, sensor, and output ports | `GigaSignalCore` |

The application libraries never depend on Arduino APIs. Lesson 18's
composition root owns those adapters. See the
[Stage 3 architecture guide](../docs/stage-3-architecture.md) and
[ADR 0001](../docs/decisions/0001-stage-3-dependency-direction.md).

Lesson-local copies remain in Stages 1–2 as historical learning checkpoints.
Automated `cmp` checks prevent silent drift among those snapshots and prove
that the initial `GigaSignalCore` extraction matches Lesson 15 byte-for-byte.

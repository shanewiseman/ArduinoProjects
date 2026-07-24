# ADR 0001 — Extract inward-pointing signal libraries

Status: accepted for Stage 3

## Context

Lessons 08–15 intentionally duplicated small policy files so each lesson was
locally readable. By Lesson 15, changing the ADC boundary or filter required
coordinating multiple production copies. The integrated sketch also performed
application sequencing and Arduino effects in the same translation unit.

## Decision

1. Preserve Lesson 15 as a self-contained checkpoint.
2. Extract its tested hardware-independent files unchanged into
   `GigaSignalCore`.
3. Put orchestration in a separate `GigaSignalApplication` library that
   depends inward on the core and outward only on three port contracts.
4. Construct all real adapters in the Lesson 18 composition root.
5. Use references and static lifetime; perform no library-owned heap
   allocation.
6. Accept virtual dispatch only at boundaries with demonstrated fake and real
   implementations.

## Alternatives considered

- Keep copying files: maximizes local readability but makes future fixes and
  review increasingly fragile.
- Put Arduino calls in the reusable library: shortens the sketch but prevents
  native application tests and reverses dependency direction.
- Template every dependency: can remove virtual dispatch but spreads adapter
  types through application headers and makes the first refactor harder to
  inspect.
- Create interfaces for every policy: adds indirection without a useful
  substitute because the core functions are already deterministic.

## Consequences

The application can run unchanged with host fakes or GIGA adapters, and one
source tree owns future core policy fixes. Costs include library metadata,
explicit object-lifetime rules, virtual call overhead at three boundaries, and
a less locally self-contained Lesson 18 build. The Makefile, source map, tests,
and course narrative make those costs visible.

This decision can be revisited after measurement. A future hard timing budget
could justify static polymorphism at a hot boundary, but only with a measured
benefit and equivalent fake-driven coverage.

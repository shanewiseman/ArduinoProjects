# Course tools

The top-level [Makefile](../Makefile) enumerates and compiles every implemented
sketch, supplies the course-library discovery path, runs native policy and
fake-port tests, verifies intentional lesson-local source copies, and checks
the Stage 3 extraction against Lesson 15. The underlying Arduino CLI and C++
compiler commands remain visible in the Makefile and are repeated in lesson
READMEs where useful.

Later tools may capture serial logs, analyze timing/ADC CSV data, run native
logic tests, and perform hardware smoke tests. Each tool will state exactly what
it invokes and will not replace the architectural explanation of the firmware.

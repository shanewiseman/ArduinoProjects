# Toolchain, first upload, and recovery

The lessons work in Arduino IDE 2 and with Arduino CLI. The IDE is convenient
for the first upload and serial monitor. The CLI later makes versions and build
commands explicit enough to automate.

## What you need now

- Arduino GIGA R1 WiFi
- a **data-capable** USB-C cable
- a computer with Arduino IDE 2 or Arduino CLI
- no external circuit for Lessons 00–02

Do not attach shields or jumper wires during the initial checkout. A minimal
hardware state removes many possible failure causes.

## Arduino IDE 2 path

1. Install the current [Arduino IDE](https://www.arduino.cc/en/software).
2. Open Boards Manager and install **Arduino Mbed OS Giga Boards**.
3. Connect the board through its USB-C connector.
4. Select **Arduino GIGA R1 WiFi** under Tools > Board.
5. Select the newly appearing serial port under Tools > Port.
6. Open `lessons/00_board_checkout/00_board_checkout.ino`.
7. Click Verify, then Upload.
8. Open Serial Monitor at **115200 baud**.

Record the IDE version and board-package version in your lab notes. “Latest” is
not a reproducible version identifier once the toolchain changes. See the
[toolchain baseline](../toolchain-baseline.txt) for the known course starting
point; upgrading later should be an explicit, tested decision.

## VS Code IntelliSense

Open the repository root (`ArduinoProjects`), not only an individual lesson
directory, so VS Code loads the checked-in `.vscode` configuration. It uses the
installed Microsoft C/C++ extension and the pinned GIGA core 4.6.0 paths under
`~/.arduino15`.

Every `.ino` explicitly includes `<Arduino.h>`. Arduino's build preprocessor
would otherwise insert that include automatically, but a generic C++ language
server reads the source before Arduino preprocessing. Making the dependency
visible lets IntelliSense resolve core names such as `Serial`, `LOW`, and
`digitalWrite()` while the GIGA variant path resolves `LEDR`, `LEDG`, and
`LEDB`. Pure policy and application `.cpp` files do not receive an artificial
Arduino include.

After installing or changing a core version:

1. update the pinned paths in `.vscode/c_cpp_properties.json`;
2. run **C/C++: Reset IntelliSense Database** from the Command Palette; and
3. reopen an `.ino` file and select
   **Arduino GIGA R1 M7 (core 4.6.0)** if VS Code asks for a configuration.

The editor configuration is navigation and diagnostic assistance, not a build
authority. Use the tasks under **Terminal > Run Task**, or the Makefile commands
below, to obtain real compiler evidence.

## Arduino CLI path

The GIGA's fully qualified board name (FQBN) is
`arduino:mbed_giga:giga`. This repository was first verified with Arduino CLI
1.5.0 and Arduino Mbed OS Giga Boards core 4.6.0. Pin the core while learning so
a future package update does not silently change the experiment.

```sh
arduino-cli version
arduino-cli core update-index
arduino-cli core install arduino:mbed_giga@4.6.0
arduino-cli core list
arduino-cli board list
```

From the repository root, compile Lesson 00 with:

```sh
arduino-cli compile --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/00_board_checkout"
```

After finding the board's port in `arduino-cli board list`, upload with a command
like this, replacing `/dev/ttyACM0` with the actual port:

```sh
arduino-cli upload --fqbn arduino:mbed_giga:giga \
  --port /dev/ttyACM0 "Giga R1/Learning/lessons/00_board_checkout"
```

Then open a monitor:

```sh
arduino-cli monitor --port /dev/ttyACM0 --config baudrate=115200
```

The repository also provides a convenience target that compiles every currently
implemented lesson:

```sh
make -C "Giga R1/Learning" compile
```

The target gives each sketch an explicit directory under `Giga R1/Learning/build/arduino`
so Arduino CLI does not depend on a hidden user-cache location. That generated
directory is ignored by Git.

The explicit CLI commands remain documented so the Makefile is never a black
box. The latest repository-side compile evidence is in
[validation.md](validation.md).

## Native policy tests from Lesson 04 onward

Lessons 04 and later extract hardware-independent decisions so they can run on
the development computer. This requires a host C++14 compiler in addition to the
Arm compiler bundled with the Arduino core:

```sh
c++ --version
make -C "Giga R1/Learning" test-debouncer  # Lesson 04 only
make -C "Giga R1/Learning" test-traffic    # Lesson 05 only
make -C "Giga R1/Learning" test-press-duration  # Lesson 06 only
make -C "Giga R1/Learning" test-loop-budget     # Lesson 07 unit + integration
make -C "Giga R1/Learning" test-adc             # Lesson 08 signed ADC boundary
make -C "Giga R1/Learning" test-quantization    # Lesson 09 finite batches
make -C "Giga R1/Learning" test-sample-schedule # Lesson 10 anchored schedule
make -C "Giga R1/Learning" test-calibration     # Lesson 11 math + provenance
make -C "Giga R1/Learning" test-filter          # Lesson 12 one-pole state
make -C "Giga R1/Learning" test-pwm             # Lesson 13 mapper/controller/protocol
make -C "Giga R1/Learning" test-dac             # Lesson 14 mapper/controller/protocol
make -C "Giga R1/Learning" test-signal-console  # Lesson 15 integrated pure pipeline
make -C "Giga R1/Learning" test-reusable-core   # Lesson 16 extraction/link boundary
make -C "Giga R1/Learning" test-signal-application # Lessons 17–18 injected app
make -C "Giga R1/Learning" test-host       # aggregate
```

If the host executable has another name, pass it explicitly, for example:

```sh
make -C "Giga R1/Learning" test-host HOST_CXX=clang++
```

Run all native tests and every Arduino compile with:

```sh
make -C "Giga R1/Learning" verify
```

Native tests prove policy behavior for supplied inputs and timestamps; they do
not exercise GPIO, USB, the Mbed runtime, or the physical board. The
[Makefile](../Makefile) exposes every exact aggregate compiler command; lesson
READMEs repeat direct commands where they improve the experiment. The aggregate
also checks that lesson-local production snapshots remain byte-identical to
their tested canonical sources and that the Stage 3 core extraction remains
byte-identical to Lesson 15's production policies.

## Course library discovery from Lesson 16 onward

Lessons 16–18 use libraries checked into this course rather than a hidden
global Arduino library folder. The Makefile supplies:

```text
--libraries "Giga R1/Learning/libraries"
```

When compiling one of those sketches directly from the repository root, use:

```sh
arduino-cli compile --warnings all \
  --libraries "Giga R1/Learning/libraries" \
  --fqbn arduino:mbed_giga:giga \
  "Giga R1/Learning/lessons/18_layered_signal_firmware"
```

In Arduino IDE, add or symlink the course libraries through a deliberate
sketchbook/library workflow and record what you did; do not silently copy a
second editable version. CLI is the reproducible Stage 3 reference path.

## Understand the upload path

```text
.ino source
   -> Arduino preprocessing and C++ compilation
   -> link with ArduinoCore-mbed and libraries
   -> firmware image for the M7 target
   -> bootloader/upload transport over USB
   -> reset and execute setup(), then loop()
```

“Compilation failed” and “upload failed” are different classes of fault. The
first happens before the board is needed. The second means a valid image was
built but the tool could not transfer or start it.

## If compilation fails

Check, in this order:

1. Board selection is **Arduino GIGA R1 WiFi**, not a similarly named board.
2. The `arduino:mbed_giga` board package is installed.
3. The sketch directory and `.ino` file have exactly the same name.
4. The first error in the log, not the cascade of errors after it.

## If upload fails

1. Close any other serial monitor using the port.
2. Disconnect all external hardware.
3. Confirm the cable supports data and try a direct computer USB port.
4. Press RESET once, wait for the port to return, reselect it, and retry.
5. If the application interferes with USB, quickly press RESET twice to request
   bootloader mode; the port identity may change, so select it again.
6. Reconnect USB and retry with Lesson 00 as the known-good sketch.

Avoid pressing or holding BOOT0 casually. It selects an STM32 boot path and is
not part of the normal Arduino upload loop.

## What to capture for a useful diagnosis

- OS, IDE/CLI version, and GIGA board-package version
- exact board selection/FQBN
- full first compiler error or uploader error
- whether a serial port appears before and after RESET
- whether the power LED and RGB sequence appear
- whether the cable is known to carry data

That evidence usually separates source, toolchain, USB, bootloader, and hardware
problems quickly.

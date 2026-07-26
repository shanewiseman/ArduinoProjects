# Waveshare 2.9-inch simple text terminal

This project turns an Arduino GIGA R1 WiFi and a black-and-white Waveshare
2.9-inch **V2/SSD1680** e-paper module into a small USB serial terminal. Each
submitted line appears at the next row down, preserving chronological
top-to-bottom order.

The terminal uses a 296 × 128 landscape layout with a fixed 7 × 12 character
cell:

- 42 printable ASCII characters per line
- 10 visible rows
- oldest visible line at the top and newest visible line at the bottom
- in F and P modes, an eleventh line discards the oldest row and scrolls the
  remaining rows up
- in B mode, each completed ten-line page replaces the previous page
- fixed-size buffers only; no Arduino `String` or dynamic history allocation

This driver is exclusively for the black-and-white V2/SSD1680 296 × 128
module. Do not use it with older revisions, three-color `(B)` or `(C)`,
four-gray, or `(D)` displays; those variants use different controllers or
command sequences.

## Wiring

Disconnect USB and every other power source before changing the wiring.

| Waveshare module | GIGA R1 WiFi | Purpose |
|---|---|---|
| VCC | 3.3V | Module power |
| GND | GND | Common ground |
| DIN | D11 / COPI (MOSI) | `SPI1` data from GIGA to display |
| CLK | D13 / SCK | `SPI1` clock |
| CS | D10 | Active-low chip select |
| DC | D9 | Data/command selection |
| RST | D8 | Active-low display reset |
| BUSY | D7 | Display busy status |

D12/CIPO (MISO) is not connected because this display's SPI interface is
write-only. Keep jumper wires short and make sure the ground connection is
secure.

The GIGA uses 3.3 V GPIO logic. This project powers the module from 3.3 V so the
power and signal domains agree. Do not feed 5 V signals into GIGA pins.

## Build

From the repository root, run the native tests and compile the sketch:

```sh
make -C "Giga R1/E-Paper/SimpleTextTerminal" verify
```

The Makefile writes generated files beneath
`Giga R1/E-Paper/SimpleTextTerminal/build/`.

The equivalent direct compile command is:

```sh
arduino-cli compile \
  --warnings all \
  --fqbn arduino:mbed_giga:giga \
  --build-path "Giga R1/E-Paper/SimpleTextTerminal/build/arduino" \
  "Giga R1/E-Paper/SimpleTextTerminal"
```

Upload after replacing `/dev/ttyACM0` with the GIGA's port:

```sh
arduino-cli upload \
  --fqbn arduino:mbed_giga:giga \
  --port /dev/ttyACM0 \
  --build-path "Giga R1/E-Paper/SimpleTextTerminal/build/arduino" \
  "Giga R1/E-Paper/SimpleTextTerminal"
```

No third-party Arduino library installation is required.

## Host-driven J-Link MCP PASS demonstration

`bridge_pass_demo.py` proves the display path without putting SSD1680 logic or
the word `PASS` in the GIGA firmware. The Python host creates the initialization
commands, full-update waveform transfers, white clear image, and a 292 × 126
`PASS` framebuffer. The temporary communication firmware only executes generic
GPIO and SPI transactions requested through J-Link MCP.

The demo uses the wiring table above: SPI1 is D13 SCK and D11 MOSI with D10 CS;
D9 and D8 are explicitly claimed as DC and reset, so the bridge cannot also use
their overlapping I2C1 function. D7 is verified against both internal pulls and
must show an asserted-and-returned BUSY cycle for both the clear and PASS
refreshes.
Timestamped D7 change events are captured in the bridge queue so MCP round-trip
latency cannot hide a short BUSY transition.

From the J-Link MCP repository, after starting its GIGA Compose overlays, run:

```sh
cd /home/swiseman/repositories/j-link_mcp

.venv/bin/python \
  "../ArduinoProjects/Giga R1/E-Paper/SimpleTextTerminal/bridge_pass_demo.py" \
  --execute \
  --probe-serial 000802008248 \
  --board-serial 0045002B3333511632363530
```

`--execute` is required because the workflow temporarily replaces the GIGA M7
image. Before doing so, it backs up and hashes the complete 2 MiB internal
flash. In a `finally` recovery path it restores that exact backup, verifies all
bytes through J-Link, compares the boot/protection register snapshot, resets M7
to run, transiently releases the normally boot-held M4, resumes both cores,
proves they reconnect, and verifies the MCP audit chain. Successful evidence is
written to `build/bridge-pass-evidence.json`.

The Waveshare module has no MISO connection. Returned SPI bytes are therefore
checked only as bridge response-length and SHA-256 evidence; they are explicitly
not treated as SSD1680 readback. End-to-end display evidence consists of the D7
BUSY electrical test, both observed refresh cycles, and the retained visible
`PASS` image.

## Automated 100-line Bible stream

`stream_bible.sh` compiles the sketch, runs its host tests, uploads the V2 build,
selects ten-line batched page mode, and sends 100 display-ready lines from the
beginning of KJV Genesis. The firmware refreshes once per page, reducing the
stream from 100 display updates to 10. Each page remains visible for at least
five seconds by default. The script still waits for every `ready>` prompt so
serial input remains synchronized.

From the repository root:

```sh
"Giga R1/E-Paper/SimpleTextTerminal/stream_bible.sh"
```

The defaults are `/dev/ttyACM0`, 115200 baud, a five-second page duration, and
a 30-second timeout for each firmware prompt. Override them when needed:

```sh
"Giga R1/E-Paper/SimpleTextTerminal/stream_bible.sh" \
  --port /dev/ttyACM1 \
  --page-seconds 10 \
  --timeout 45
```

Run the script with `--help` to see all options. The invoking user must have
permission to read and write the serial device. Lines 1–9 of each page are
buffered immediately; every tenth line waits for the page refresh and its
configured display duration. The final display contains lines 91–100.

The offline fixture is `bible_kjv_first_100x42.txt`. It contains exactly 100
ASCII lines, each no wider than 42 characters, sourced from the public-domain
KJV Genesis text described under References and attribution.

## Startup wiring preflight

Before displaying the refresh-mode menu, the sketch prints a wiring preflight
report. It performs two checks:

1. It applies the GIGA's weak pull-up and pull-down to D7 in turn. A connected,
   actively driven BUSY output should hold the same value against both pulls.
   If D7 follows the pulls, BUSY is probably disconnected or floating.
2. During the initial white refresh, it verifies that BUSY leaves its sampled
   idle level and returns before the timeout. The report includes the observed
   idle level and timing.

Typical successful output looks like:

```text
Startup wiring preflight:
  Display controller:    V2 (SSD1680)
  BUSY actively driven: PASS
    with GIGA pull-up:   LOW
    with GIGA pull-down: LOW
  SPI1/CS/DC/RST: configured (write-only; no electrical readback)
  Initial refresh BUSY cycle: PASS
    idle level:          LOW
    assertion delay:     1 ms
    active duration:     3000 ms
```

The timings and idle level are examples, not required values. Because this
display has no SPI return-data connection, software cannot prove that DIN,
CLK, CS, DC, or RST reaches the correct display pin. Their end-to-end evidence
is the BUSY refresh cycle and visible panel update. A logic analyzer or
oscilloscope is required to test those wires individually.

## Use

1. Open a USB serial monitor at 115200 baud. With Arduino CLI, use raw mode so
   Enter is transmitted to line-oriented prompts:

   ```sh
   arduino-cli monitor \
     --port /dev/ttyACM0 \
     --config baudrate=115200 \
     --raw
   ```

2. Press one refresh-mode key; Enter is optional for this first selection:
   - `F` uses a full refresh for every line. This gives the cleanest image but
     visibly flashes and takes longer.
   - `P` asks for a full-cleanup interval from 1 through 255 submitted lines.
     Press Enter at the `cleanup>` prompt to use the default interval of 10.
   - `B` buffers ten lines and displays them together as one page. Pages
     normally use partial refresh; every fifth page uses a full cleanup. It
     asks how many seconds each completed page must remain visible.
3. At the P or B configuration prompt, enter a value and press Enter. An empty
   `cleanup>` uses 10 lines; an empty `page-seconds>` uses 5 seconds.
4. Wait for `ready (42 characters maximum)>`.
5. Type one line and press Enter.
6. Wait for the next `ready>` prompt before sending another line.

Refresh mode is selected once after reset. There is no timeout or automatic
refresh-mode default. Partial mode's cleanup interval defaults to 10 and
batched mode's page duration defaults to five seconds when their prompts are
submitted empty.

In F and P modes, every submitted line triggers an e-paper update. In B mode,
lines 1–9 report `buffered N/10` without changing the display; line 10 refreshes
the completed page. The firmware withholds the next `ready>` prompt until the
configured 1–255 second display duration has elapsed, guaranteeing that the
page persists before another page can be streamed. It then starts a new empty
internal page. Send Ctrl+L (ASCII form-feed, `0x0C`) to display a nonempty short
page; the same display duration applies. Ctrl+L on an empty batch reports that
there is nothing to flush. Pending text that has not been submitted with Enter
is not included in the flush and remains editable.

The input adapter accepts printable ASCII, Backspace, Delete, CR, LF, and CRLF.
CRLF is treated as one Enter. Pressing Enter on an empty input submits a blank
row. If more than 42 characters are entered, the first 42 are retained, later
characters are discarded, and one warning is printed. Backspace or Delete can
still edit the retained line.

Display refresh is deliberately synchronous in this first demonstration.
Typing while a refresh is in progress, or while a B-mode page is being held,
can overflow the USB receive buffer, so wait for the prompt.

## Orientation

The default is a 270-degree landscape rotation. If text is upside down, change
this constant in `SimpleTextTerminal.ino`:

```cpp
constexpr FrameBuffer::LandscapeRotation DISPLAY_ROTATION =
    FrameBuffer::LandscapeRotation::Degrees90;
```

No driver or framebuffer changes are required.

## Troubleshooting

### `BUSY did not assert`

Check:

- the module is the black-and-white V2/SSD1680 296 × 128 version;
- VCC is connected to 3.3V and GND is common;
- DIN is on D11 and CLK is on D13;
- CS/DC/RST/BUSY match the table;
- no connection was accidentally made to D12 instead of D11.

The V2 driver avoids relying on a hard-coded BUSY polarity: it samples the idle
level, waits for BUSY to change, and then waits for it to return. A missing
transition therefore indicates a wiring, power, or SPI problem.

### `Invalid selection` at `mode>`

Mode selection is immediate and accepts one `F`, `P`, or `B` byte; the firmware
echoes that byte after `mode>`. Empty CR/LF input is ignored. If the selected
letter still does not appear, make sure the serial program is transmitting
keyboard input. For `arduino-cli monitor`, use the `--raw` command shown under
Use. Raw mode is also required to transmit Enter at the P- and B-mode
configuration prompts.

### `BUSY follows internal pulls`

D7 read HIGH with its pull-up and LOW with its pull-down, which strongly
suggests that the input is floating. Check the BUSY-to-D7 jumper and the common
ground. This is a preflight failure, so no SPI refresh is attempted.

### `BUSY did not return idle`

The refresh exceeded the 10-second safety timeout. Check power stability,
wiring length, display version, and the BUSY connection. Reset the GIGA after
correcting the fault.

### Text is mirrored or upside down

First switch the rotation constant as described above. If the output is
mirrored rather than rotated, confirm that the display is the supported
black-and-white V2/SSD1680 296 × 128 module.

## References and attribution

- Waveshare `epd2in9_V2` example for the SSD1680 command sequence and LUTs
- [Project Gutenberg KJV Genesis eBook 8001](https://www.gutenberg.org/ebooks/8001)
  for the automated stream's public-domain-in-the-USA text
- [Waveshare 2.9-inch module manual](https://www.waveshare.com/wiki/2.9inch_e-Paper_Module_Manual)
- [Arduino GIGA R1 WiFi pinout](https://docs.arduino.cc/resources/pinouts/ABX00063-full-pinout.pdf)
- [Third-party notices](THIRD_PARTY_NOTICES.md)

Physical display behavior still requires validation on the connected hardware.

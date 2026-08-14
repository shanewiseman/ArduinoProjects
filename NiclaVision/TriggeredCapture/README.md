# Nicla Vision Detection-Triggered Capture

This project demonstrates event-driven image transfer. The Nicla continuously
captures and examines images locally, but it sends an image over USB serial
only when an example detector triggers.

The demonstration detector computes the LAB L-channel mean in the center
`160x120` region of each QVGA frame and recognizes a cover/uncover sequence:

- A score of `25` or below latches the covered state.
- It then waits for a score of at least `35`.
- The increase must be at least `12` overall and `8` in one frame, separating
  hand removal from gradual automatic-exposure changes.
- After transmitting, another covered frame is required before the next event.

The transmitted image is the exact frame on which the uncover transition was
detected. This state machine is intended to make repeatedly covering and
uncovering the lens deterministic even as automatic exposure adapts.

## Startup camera calibration

Immediately after boot, the Nicla lets the GC2145's automatic exposure control
(AEC) and automatic white balance (AWB) settle for three seconds. It then
disables further AEC and AWB updates, which holds the sensor's internally
selected exposure/gain and color state. Keep the lens uncovered and pointed at
the normal scene during this startup interval.

The held settings remain unchanged while the detection application runs, so
covering the lens cannot cause the sensor to keep adapting. OpenMV's GC2145
driver does not expose numeric exposure/gain readback or a separate manual gain
control; the hold operates through the sensor's AEC enable bit. Press **C** in
the viewer to repeat the three-second calibration after the lighting or camera
position changes. Keep the lens uncovered while recalibrating.

## Files

- `main.py` — OpenMV/MicroPython firmware script installed on the Nicla.
- `triggered_capture.py` — live host viewer and JPEG event recorder.
- `PROTOCOL.md` — command and binary packet specification.
- `requirements.txt` — host Python dependencies.

## Data path

```text
GC2145 -> QVGA RGB565 framebuffer -> example_detection(frame)
                                      | false: discard locally
                                      ` true: hardware-assisted JPEG compression
                                              -> 28-byte header + JPEG -> USB VCP
```

The project bypasses OpenMV's 32 KiB preview stream buffer. Only a triggering
frame is JPEG-compressed on the Nicla, at quality 75, and the host writes those
JPEG bytes directly to disk without re-encoding them.

## Host setup

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
```

## Install `main.py` on the Nicla

Open this directory's `main.py` in OpenMV IDE and select:

1. **Tools > Save open script to OpenMV Cam (as main.py)**
2. **Tools > Reset OpenMV Cam**

Only one `/flash/main.py` runs at boot. Installing this example replaces the
currently active board script, but it does not alter the other project copies
on the host.

## Run the automatic example

Start the live receiver:

```sh
.venv/bin/python triggered_capture.py
```

The receiver opens a live event window and arms the detector. Point the center
of the camera at a bright light or bright display. Each triggering image is
displayed and written under `detections/`. Move back to a darker view to rearm
the detector before presenting another bright view.

Viewer controls:

- **T** forces a test capture.
- **A** arms or rearms automatic detection.
- **D** disarms automatic detection.
- **C** recalibrates and holds AEC and white balance.
- **P** prints the current score and detector state in the terminal.
- **Q**, **Escape**, or closing the window exits.

Receive five separate detection events:

```sh
.venv/bin/python triggered_capture.py --count 5 --hold 5
```

## Force a transport test

This captures one image without requiring a bright scene. The packet is marked
as a forced trigger:

```sh
.venv/bin/python triggered_capture.py --trigger
```

The viewer remains open after that initial forced image and continues waiting
for automatic events. For an automated one-shot check without a window:

```sh
.venv/bin/python triggered_capture.py --headless --trigger --count 1
```

Use `--no-save` to view without recording files. Use `--scale 2` to make the
window smaller.

Use `--list` to show available serial devices, or `--port DEVICE` to select the
Nicla explicitly when needed.

## Replacing the detector

Replace only `example_detection(frame)` in `main.py`. It must return a
`(triggered, score)` pair. `triggered` controls whether the current framebuffer
is transmitted; `score` is recorded in the packet header for diagnostics.

For a neural-network detector, blob detector, motion detector, or GPIO event,
preserve the important ownership rule: call `capture_and_send()` with the
frame that caused the event, and do not take another snapshot until its JPEG
payload has been completely transmitted.

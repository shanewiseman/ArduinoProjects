# Nicla Vision USB LiveStream

This project continuously captures QVGA color images on the Nicla Vision and
displays them on a host computer using the official OpenMV Protocol V2 stream.
It is separate from `../SimpleCapture` and does not use that project's custom
`CAPTURE` protocol.

The device still acquires individual images with `csi.CSI.snapshot()`. OpenMV
turns those repeated snapshots into a low-latency stream whose older frames are
dropped when the host cannot keep up.

## Files

- `main.py` — MicroPython camera loop for the Nicla Vision.
- `live_stream.py` — host viewer, automatic Nicla selector, and headless tester.
- `requirements.txt` — official OpenMV host package and its viewer dependencies.

## Install the host dependency

From this directory:

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
```

OpenMV IDE must be disconnected before starting the host viewer. The viewer and
IDE cannot control the same OpenMV protocol interface simultaneously.

## Run the viewer

List connected serial devices:

```sh
.venv/bin/python live_stream.py --list
```

When exactly one Nicla Vision is attached, start the viewer with:

```sh
.venv/bin/python live_stream.py
```

The attached Arduino GIGA is ignored by the automatic selector. If detection is
ambiguous, pass the Nicla's port explicitly:

```sh
.venv/bin/python live_stream.py --port /dev/serial/by-id/<nicla-id>
```

Press **Q**, **Escape**, or close the window to stop. `Ctrl-C` also stops a
headless run.

By default, the host attaches to the `main.py` already running on the board and
does not stop or replace it. Install this directory's `main.py` on the board as
described below before using the viewer.

## Headless validation

Receive 30 frames without opening a window:

```sh
.venv/bin/python live_stream.py --headless --frames 30
```

The host program reports received FPS and actual USB wire throughput once per
second. The board loop intentionally does not print periodic telemetry, which
prevents stale stdout events from accumulating while no host is connected.

## JPEG transport

The OpenMV stream compresses each frame as JPEG on the board, then returns
decoded RGB888 pixels to the host viewer. The GC2145 has no native JPEG output,
so OpenMV performs this conversion after capture.

## Install the board script

To make continuous capture start at boot, open `main.py` in OpenMV IDE and
select:

1. **Tools > Save open script to OpenMV Cam (as main.py)**
2. **Tools > Reset OpenMV Cam**

Reset the board, then run the normal viewer command:

```sh
.venv/bin/python live_stream.py
```

Deploy either `LiveStream/main.py` or `SimpleCapture/main.py` as the board's
single boot-time `main.py`, depending on which behavior should start after a
reset. Keeping both source directories on the host does not create a conflict.

## Official references

- [OpenMV USB streaming tutorial](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/tools/openmv-py/streaming-frames.html)
- [`openmv.Camera` host API](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/tools/openmv-py/api-reference.html)
- [`csi.CSI` MicroPython API](https://docs.openmv.io/v5.0.0/library/omv.csi.html)
- [Framebuffer behavior](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/vision/csi/framebuffers.html)

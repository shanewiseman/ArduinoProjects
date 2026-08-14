# Nicla Vision Raw USB Stream

This project streams full-resolution QVGA RGB565 frames from the Nicla Vision
over its USB virtual COM port. It does not use OpenMV Protocol V2, does not use
the 32 KiB preview stream framebuffer, and performs no JPEG compression on the
Nicla.

`../LiveStream` remains the separate OpenMV/JPEG implementation.

## Pipeline

```text
GC2145 -> QVGA RGB565 application framebuffer -> USB VCP
       -> host RGB565-to-RGB888 conversion -> display or host JPEG encoder
```

Each frame is 153,600 bytes. At 20 FPS, the raw image payload alone is 24.576
Mbit/s. The host reports the measured raw payload rate and any sequence gaps.

## Verified baseline

The initial hardware validation on the Nicla Vision with OpenMV 5.0.0 received
100 consecutive frames at 20.3 FPS and 24.93 Mbit/s of raw payload with no
sequence gaps. A separate 20-frame test exercised RGB565 conversion and the
Pygame display path at 20.7 FPS. The host also encoded a received raw frame as
a valid QVGA JPEG.

## Files

- `main.py` — boot-time MicroPython raw-frame transmitter for the Nicla.
- `raw_usb_stream.py` — host receiver, viewer, benchmark, and JPEG saver.
- `PROTOCOL.md` — revision 1 binary wire-format specification.
- `requirements.txt` — host Python packages.

## Host setup

```sh
python3 -m venv .venv
.venv/bin/python -m pip install -r requirements.txt
```

OpenMV IDE and other Nicla programs must be disconnected before running the
receiver. The attached GIGA can remain connected; automatic selection matches
the Nicla USB identity and ignores other boards.

## Install the device script

Open this directory's `main.py` in OpenMV IDE and select:

1. **Tools > Save open script to OpenMV Cam (as main.py)**
2. **Tools > Reset OpenMV Cam**

Only one boot-time `/main.py` exists on the board. Installing this project
changes what the Nicla runs after reset but does not modify the files in the
other host project directories.

## Run

List devices:

```sh
.venv/bin/python raw_usb_stream.py --list
```

Open the live viewer:

```sh
.venv/bin/python raw_usb_stream.py
```

Press **S** to encode the current raw frame as a JPEG on the host. Press **Q**,
**Escape**, or close the window to stop.

Benchmark 30 frames without RGB conversion or display work:

```sh
.venv/bin/python raw_usb_stream.py --headless --frames 30
```

Receive ten raw frames and encode the last one as a host-side JPEG:

```sh
.venv/bin/python raw_usb_stream.py \
  --headless --frames 10 --save-last raw-capture.jpg
```

The serial baud setting is not the physical USB data rate. It selects a normal
CDC virtual-COM session; USB High-Speed packet scheduling controls the actual
transfer.

## Important behavior

- The 32 KiB OpenMV preview buffer is bypassed.
- The transmitter holds an application framebuffer until the host receives the
  entire frame.
- Backpressure from a slow host reduces capture FPS instead of truncating a
  frame.
- `STOP` takes effect only between frames.
- The protocol has a sequence number but no application-level CRC; USB already
  validates and retries corrupted link packets.
- This implementation tests the MicroPython `USB_VCP` path. A compiled custom
  USB bulk endpoint may achieve higher throughput if VCP or Python becomes the
  limiting layer.

See `PROTOCOL.md` for the exact 24-byte header and pixel layout.

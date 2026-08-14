# Nicla Vision Image-Capture API Specification

Status: project reference, revision 1
Target: Arduino Nicla Vision with OpenMV firmware 5.0.0
Firmware language: MicroPython 1.28
Last reviewed: 2026-08-03

## 1. Scope

This document describes the image-capture interfaces available to projects in
this directory. It covers:

1. the supported OpenMV MicroPython camera API on the Nicla Vision;
2. continuous capture and streaming choices;
3. the custom USB wire protocol implemented by `SimpleCapture`; and
4. the official OpenMV host API that should be used for a future live-stream
   application.

This is a project-specific summary of the official APIs, not a replacement or
verbatim copy of the OpenMV documentation. Links to the authoritative sources
appear in [References](#8-references).

The words **MUST**, **SHOULD**, and **MAY** describe protocol requirements in
the usual normative sense.

## 2. Hardware and software baseline

| Component | Baseline |
| --- | --- |
| Board | Arduino Nicla Vision |
| Image sensor | GC2145, 2-megapixel color camera |
| Device firmware | OpenMV 5.0.0 |
| Device runtime | MicroPython 1.28 |
| Camera module | `csi` |
| Camera class | `csi.CSI` |
| Current verified capture | QVGA, 320 x 240, `RGB565` |
| Current transfer encoding | Software-compressed JPEG, quality 50 |
| Current host transport | USB CDC virtual serial port |

OpenMV 5 replaced the older module-level `sensor` API with the object-oriented
`csi.CSI` API. New code in this directory SHOULD use `csi`.

The GC2145 does not produce JPEG through the `csi.JPEG` sensor mode. OpenMV
documents that sensor JPEG mode for OV2640 and OV5640 cameras only. Nicla code
SHOULD capture a supported uncompressed format such as `RGB565`, then use
`Image.compress()`/`Image.to_jpeg()` when a JPEG payload is required.

## 3. OpenMV camera API

### 3.1 Minimum initialization

```python
import csi

camera = csi.CSI()
camera.reset()
camera.pixformat(csi.RGB565)
camera.framesize(csi.QVGA)
camera.snapshot(time=2000)  # discard settling frames
```

`csi.CSI()` selects the primary camera by default. On the Nicla Vision this is
the onboard GC2145.

### 3.2 Core calls

| Call | Result |
| --- | --- |
| `csi.CSI(cid=-1, delays=True, fflush=True, stream=None)` | Construct a camera interface. |
| `camera.reset(hard=True)` | Initialize and reset the sensor. |
| `camera.snapshot()` | Block until an image is available and return an `image.Image`. |
| `camera.snapshot(blocking=False)` | Return an image if ready, otherwise `None`. |
| `camera.snapshot(time=ms)` | Run/discard captures for the requested settling time, then return `None`. |
| `camera.snapshot(frames=n)` | Run/discard the requested number of frames, then return `None`. |
| `camera.readable()` | Report whether `snapshot()` can return without blocking. |
| `camera.pixformat(value)` | Set the sensor pixel format. With no argument, read it. |
| `camera.framesize(value)` | Set a named or `(width, height)` frame size. With no argument, read it. |
| `camera.window((x, y, w, h))` | Restrict capture to a region of interest. |
| `camera.framerate(rate)` | Request or read the sensor frame rate. Actual support is sensor-dependent. |
| `camera.framebuffers(count)` | Select single, double, triple, or FIFO buffering. |
| `camera.flush()` | Copy the current frame to the IDE/host preview. |
| `camera.sleep(True/False)` | Put the camera to sleep or wake it. |
| `camera.shutdown(True/False)` | Enter or leave the lower-power shutdown state; reset after waking. |

The generic `csi` API accepts `GRAYSCALE`, `RGB565`, `BAYER`, and `YUV422`
pixel-format constants, but the exact combination of format, resolution, frame
rate, and image-processing operations remains sensor- and memory-dependent.
Code MUST handle `ValueError`, `OSError`, or allocation failure when requesting
an unsupported combination.

### 3.3 Image conversion

```python
frame = camera.snapshot()
jpeg = frame.compress(quality=50)
payload = bytes(jpeg)
```

JPEG `quality` is in the range 0 through 100. Higher values usually create
larger payloads and require more compression workspace. A setting of 50 is the
verified value for `SimpleCapture`; quality 85 was not reliable in that
project's QVGA memory configuration.

### 3.4 Capture and buffering behavior

The GC2145 normally emits frames continuously. `snapshot()` retrieves a frame
from the OpenMV framebuffer pool; it does not inherently mean that the sensor
was idle and began a new exposure at that call.

| Buffer count | Behavior | Typical use |
| --- | --- | --- |
| `1` | Capture and processing share one buffer; lowest RAM use and lowest throughput. | Memory-constrained processing. |
| `2` | DMA fills one buffer while code reads the other. Older captures may be overwritten. | General capture. |
| `3` | Capture and processing are more fully decoupled; newest completed frame is returned. | Low-latency live view. |
| `4` or more | Frames are queued in capture order as a video FIFO. | Bursts, recording, or brief host stalls. |

With the default `fflush=True`, an overflowing FIFO discards queued old frames
so a later `snapshot()` returns recent data. Constructing the camera with
`csi.CSI(fflush=False)` preserves queued frames by pausing capture when the FIFO
fills. The latter is useful for a finite burst where every queued frame matters,
but it is not a lossless unlimited stream.

`csi.IOCTL_SET_TRIGGERED_MODE` exists only for sensors that implement triggered
capture. The official API does not establish GC2145 support for this operation,
so projects in this directory MUST NOT assume the Nicla supports hardware-
triggered exposure without a separate hardware validation.

### 3.5 Capture patterns

#### One frame

```python
frame = camera.snapshot()
```

#### Continuous blocking capture

```python
while True:
    frame = camera.snapshot()
    process(frame)
```

#### Cooperative/non-blocking capture

```python
while True:
    frame = camera.snapshot(blocking=False)
    if frame is not None:
        process(frame)
    service_other_work()
```

The non-blocking form is appropriate when camera acquisition must coexist with
USB, UART, networking, or `asyncio` work.

## 4. Streaming interfaces

### 4.1 Official OpenMV USB stream — preferred for live viewing

OpenMV Protocol V2 provides a framed, sequenced, CRC-checked USB protocol with
separate channels for stream images, standard output, and custom data. On the
device, a normal loop repeatedly calls `snapshot()`. On the host, the official
`openmv` Python package enables streaming and reads the newest frame.

Device script:

```python
import csi

camera = csi.CSI(stream=True)
camera.reset()
camera.pixformat(csi.RGB565)
camera.framesize(csi.QVGA)

while True:
    camera.snapshot()
```

Host-side API:

```python
from openmv import Camera

with Camera("/dev/ttyACM0") as camera:
    camera.stop()
    camera.exec(device_script)
    camera.streaming(True)

    while True:
        frame = camera.read_frame()
        if frame is not None:
            consume(frame)
```

Relevant `openmv.Camera` calls are:

| Call | Purpose |
| --- | --- |
| `Camera(port)` | Create the host proxy. USB uses the default protocol baud of 921600. |
| `connect()` / `disconnect()` | Open/close the protocol session. A context manager calls these automatically. |
| `stop()` | Stop the currently running MicroPython script. |
| `exec(source)` | Upload and run MicroPython source for the current session. |
| `streaming(True)` | Enable JPEG-compressed preview transport. |
| `streaming(True, raw=True, resolution=(w, h))` | Enable scaled, uncompressed transport. |
| `read_frame()` | Return the newest frame dictionary, or `None`. |
| `read_stdout()` | Read pending script output. |
| `read_status()` | Poll readiness of registered protocol channels. |

`read_frame()` returns a dictionary containing:

| Key | Type | Meaning |
| --- | --- | --- |
| `width` | `int` | Returned image width. |
| `height` | `int` | Returned image height. |
| `format` | `int` | OpenMV source pixel-format identifier. |
| `depth` | `int` | Compressed byte count for a compressed source. |
| `data` | `bytes` | Host-decoded RGB888 pixels, `width * height * 3` bytes. |
| `raw_size` | `int` | Bytes transferred over USB before host decoding. |

The stream buffer is overwritten by new snapshots. A slow host therefore drops
old frames and receives the newest frame, which is desirable for a responsive
viewer but not for lossless scientific acquisition.

The OpenMV IDE, the official host protocol, and `SimpleCapture` all control the
same board connection. A host application MUST own the relevant interface
exclusively. Starting an official `openmv.Camera` session may stop or replace
the `main.py` script for that session.

### 4.2 RTSP over Wi-Fi

OpenMV includes an `rtsp.rtsp_server` whose `stream()` method repeatedly calls
an image callback and sends JPEG video to a single RTSP client. The Nicla
Vision is explicitly supported by `network.WLAN` through its CYW43 Wi-Fi radio.
A client can consume a configured stream at a URL such as:

```text
rtsp://<nicla-ip>:554/
```

RTSP is appropriate for an untethered viewer. It has higher setup complexity
and less predictable latency and throughput than the USB connection.

### 4.3 Custom continuous USB transport

A project MAY repeatedly JPEG-compress frames and send them over `pyb.USB_VCP`,
but it then owns framing, recovery, validation, flow control, and frame-drop
policy. For new live-view work, OpenMV Protocol V2 SHOULD be preferred unless a
custom wire format is a requirement.

## 5. SimpleCapture USB protocol

### 5.1 Scope and transport

This section specifies the custom protocol implemented by:

- device: `SimpleCapture/main.py`
- host: `SimpleCapture/capture_image.py`

The protocol is revision 1 and has no on-wire version negotiation.

| Property | Value |
| --- | --- |
| Transport | USB CDC virtual serial (`pyb.USB_VCP`) |
| Host configured baud | 115200; informational for USB CDC |
| Host DTR | MUST be asserted |
| Command framing | ASCII command terminated by LF (`0x0A`) |
| Response framing | ASCII status lines plus a length-delimited binary JPEG |
| Concurrency | One request at a time; clients MUST NOT pipeline commands |
| Integrity | JPEG markers and byte length only; no CRC or sequence number |

The device disables Ctrl-C interpretation with `USB_VCP.setinterrupt(-1)` so a
`0x03` byte inside binary data is not treated as an interrupt.

### 5.2 Commands

Commands are case-insensitive because the device strips surrounding whitespace
and converts the received line to uppercase.

#### `PING`

Request:

```text
PING\n
```

Successful response:

```text
READY\n
```

Failure response:

```text
ERR camera_not_ready <detail>\n
```

`PING` lazily initializes the camera if it has not already been initialized.

#### `CAPTURE`

Request:

```text
CAPTURE\n
```

The first response is:

```text
BUSY\n
```

On success it is followed by:

```text
FRAME <width> <height> JPEG <byte-count>\n
<exactly byte-count binary JPEG bytes>\nEND\n
```

The current implementation always reports `320 240`. `byte-count` is a decimal
integer describing only the JPEG payload; it excludes the header and the five-
byte end marker `\nEND\n`.

The JPEG payload MUST begin with JPEG SOI bytes `FF D8` and end with JPEG EOI
bytes `FF D9`.

Capture failure responses are:

```text
ERR camera_not_ready <detail>\n
ERR capture_failed <detail>\n
```

#### Unknown or oversized commands

```text
ERR unknown_command\n
ERR command_too_long\n
```

The device clears an unterminated receive buffer after it exceeds 32 bytes.

### 5.3 Unsolicited connection status

When the device first observes a connected USB VCP host, it sends:

```text
READY\n
```

This unsolicited line means the command loop sees the USB connection. It does
not prove the camera has completed initialization. A client requiring positive
camera readiness SHOULD send `PING` and wait for its `READY` response.

### 5.4 State sequence

```text
Host                                      Nicla
 |                                          |
 |<--------------- READY ------------------|  USB connected (optional)
 |                                          |
 |---------------- CAPTURE ---------------->|
 |<---------------- BUSY -------------------|
 |                                          |  initialize, expose, compress
 |<---- FRAME 320 240 JPEG <byte-count> -----|
 |<====== exactly <byte-count> bytes =======|
 |<--------------- \nEND\n -----------------|
```

After reading a `FRAME` header, the host MUST switch from line parsing to an
exact-length binary read. It MUST NOT search the JPEG data for newline or `END`,
because those byte sequences may occur inside a valid JPEG. Only after reading
the declared number of bytes may it read and validate the end marker.

### 5.5 Host validation requirements

A conforming host SHOULD:

1. assert DTR before sending a command;
2. ignore an unsolicited `READY` while waiting for a capture;
3. accept and display `BUSY` while continuing to wait;
4. reject a header other than `FRAME <w> <h> JPEG <n>`;
5. impose a locally chosen maximum payload size;
6. read exactly `n` bytes before reading the end marker;
7. verify `\nEND\n`;
8. verify JPEG SOI and EOI markers; and
9. fail the transaction on a timeout or any `ERR` line.

The supplied host uses a maximum JPEG size of 1,000,000 bytes and expects
exactly 320 x 240 pixels.

## 6. Selecting an interface

| Requirement | Recommended interface |
| --- | --- |
| One image on demand | `SimpleCapture` custom USB protocol |
| Lowest-effort live USB viewer | Official OpenMV Protocol V2 stream |
| Custom desktop UI | `openmv.Camera.streaming()` and `read_frame()` |
| Newest frame with low latency | Double/triple buffers and official USB stream |
| Ordered short burst | Four or more framebuffers, sized within available RAM |
| Preserve a finite queued burst | `csi.CSI(fflush=False)` with FIFO buffers |
| Untethered network viewer | RTSP over `network.WLAN` |
| Periodic/timelapse capture | Timer-driven calls to `snapshot()` and save/send |
| Event-only reporting | Continuous capture plus on-device detection |

## 7. Known limits and compatibility notes

- A video stream remains a sequence of images acquired with `snapshot()`; the
  difference is continuous looping, buffering, and transport behavior.
- Resolution, pixel format, buffering, JPEG quality, and on-device processing
  compete for the same finite memory and CPU resources.
- A framebuffer FIFO absorbs only finite stalls. It cannot guarantee lossless
  infinite capture when the consumer is slower than the producer.
- The official OpenMV USB preview is not the same as USB Video Class (UVC). It
  requires OpenMV IDE, the `openmv` package, or another Protocol V2 client.
- The current `SimpleCapture` protocol has no request ID, version field, frame
  checksum, cancellation command, or continuous-stream command.
- Multiple boards may be connected simultaneously. Host software SHOULD use a
  stable USB identity or explicit port instead of assuming `/dev/ttyACM0`.
- OpenMV API availability does not guarantee every generic method is implemented
  by the GC2145. Sensor-specific behavior MUST be tested before being treated as
  a project requirement.

## 8. References

Authoritative OpenMV 5.0.0 documentation:

- [OpenMV firmware 5.0.0 release and API migration](https://docs.openmv.io/v5.0.0/changelog/firmware/v5.0.0.html)
- [`csi` camera API](https://docs.openmv.io/v5.0.0/library/omv.csi.html)
- [`image.Image` API](https://docs.openmv.io/v5.0.0/library/omv.image.Image.html)
- [Framebuffer and capture-mode behavior](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/vision/csi/framebuffers.html)
- [Official OpenMV Python package](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/tools/openmv-py/)
- [`openmv.Camera` API reference](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/tools/openmv-py/api-reference.html)
- [Official USB streaming tutorial](https://docs.openmv.io/v5.0.0/openmvcam/tutorial/tools/openmv-py/streaming-frames.html)
- [`pyb.USB_VCP` API](https://docs.openmv.io/v5.0.0/library/pyb.USB_VCP.html)
- [`network.WLAN` API and Nicla Vision support](https://docs.openmv.io/v5.0.0/library/network.WLAN.html)
- [`rtsp` streaming API](https://docs.openmv.io/v5.0.0/library/omv.rtsp.html)

Arduino hardware documentation:

- [Nicla Vision product documentation](https://docs.arduino.cc/hardware/nicla-vision)
- [Nicla Vision datasheet](https://docs.arduino.cc/resources/datasheets/ABX00051-datasheet.pdf)

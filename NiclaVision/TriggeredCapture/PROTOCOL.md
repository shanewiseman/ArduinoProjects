# Detection-Triggered Capture Protocol

Protocol revision: 1

The device continuously captures frames for local detection, but emits a frame
packet only when the detector fires or the host explicitly sends `TRIGGER`.
The transport is the OpenMV USB virtual COM port; the configured baud value is
not the physical USB link speed.

## Commands

Commands are uppercase ASCII terminated by a newline.

| Command | Meaning |
| --- | --- |
| `ARM\n` | Enable the example brightness detector. |
| `DISARM\n` | Disable detection after any active transmission completes. |
| `TRIGGER\n` | Force the next captured frame to be emitted. |
| `CALIBRATE\n` | Auto-adjust for three seconds, then lock camera controls. |
| `PING\n` | Request a status packet. |

## Packet header

Every device packet starts with this 28-byte, little-endian header. Its Python
`struct` format is `<4sBBBBHHIIIHH`.

| Offset | Size | Field | Meaning |
| ---: | ---: | --- | --- |
| 0 | 4 | Magic | ASCII `NDET` |
| 4 | 1 | Version | `1` |
| 5 | 1 | Message type | `1` frame, `2` error, `3` status |
| 6 | 1 | Pixel format | `2` JPEG; `0` for text packets |
| 7 | 1 | Flags | Bit 0 means the event was forced by `TRIGGER` |
| 8 | 2 | Width | `320` for an image |
| 10 | 2 | Height | `240` for an image |
| 12 | 4 | Payload bytes | Variable JPEG byte count |
| 16 | 4 | Event sequence | Counts emitted images, not inspected frames |
| 20 | 4 | Capture time | Device `ticks_ms()` value |
| 24 | 2 | Detection score x100 | LAB L mean for the demonstration detector |
| 26 | 2 | Threshold x100 | Minimum uncovered brightness |

The payload immediately follows the header. Frame payloads are complete JPEG
files, including their start and end markers. Error and status payloads contain
UTF-8 text.

The event sequence intentionally does not count frames that were inspected and
discarded. Consequently, sequence gaps identify lost transmitted events, not
ordinary non-detection camera frames.

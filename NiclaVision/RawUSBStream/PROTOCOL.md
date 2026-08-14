# Nicla Vision Raw USB Protocol

Protocol revision: 1

This protocol carries complete QVGA RGB565 frames over the OpenMV firmware's
USB virtual COM port without using OpenMV Protocol V2 or the 32 KiB preview
stream framebuffer.

## Host commands

Commands are uppercase ASCII terminated by a newline.

| Command | Meaning |
| --- | --- |
| `START\n` | Begin sending complete raw frames. |
| `STOP\n` | Stop after the current complete frame. |
| `PING\n` | Return a zero-payload frame header. |

Commands are checked between frames. The device never stops in the middle of a
payload.

## Device packets

All multi-byte integers use little-endian byte order. Each packet begins with
the following 24-byte header, represented by Python's
`<4sBBBBHHIII` `struct` format:

| Offset | Size | Field | Value |
| ---: | ---: | --- | --- |
| 0 | 4 | Magic | ASCII `NRAW` |
| 4 | 1 | Version | `1` |
| 5 | 1 | Message type | `1` frame, `2` error |
| 6 | 1 | Pixel format | `1` RGB565 little-endian, `0` none |
| 7 | 1 | Flags | Reserved; currently zero |
| 8 | 2 | Width | `320` for a frame |
| 10 | 2 | Height | `240` for a frame |
| 12 | 4 | Payload bytes | `153600` for a frame |
| 16 | 4 | Sequence | Unsigned frame counter with wraparound |
| 20 | 4 | Capture time | Device `ticks_ms()`, with wraparound |

The header is immediately followed by exactly `payload bytes` bytes.

Frame pixels are row-major RGB565 values in STM32 native little-endian order:

```text
bits 15..11: red
bits 10..5:  green
bits 4..0:   blue
```

An error packet has zero width and height, pixel format zero, and a UTF-8 error
message as its payload.

USB provides link-level error detection and reliable delivery, so revision 1
does not calculate an additional per-frame CRC. The fixed payload length and
sequence number detect truncation and lost frames; a receiver can recover from
unrelated VCP output by scanning for the `NRAW` magic and validating the rest
of the header.

## Buffer ownership

The device obtains a zero-copy view of the application framebuffer and retains
that frame until both its header and all 153,600 payload bytes have been sent.
It does not call `snapshot()` during transmission. Consequently, a frame never
depends on the 32 KiB preview stream buffer and cannot be assembled from two
different captures.

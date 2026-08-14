#!/usr/bin/env python3
"""Request one Nicla Vision camera frame over USB and save it as a JPEG."""

from __future__ import annotations

import argparse
from pathlib import Path
import sys
import time

import serial
from serial.tools import list_ports


BAUD_RATE = 115_200
END_MARKER = b"\nEND\n"
EXPECTED_FORMAT = "JPEG"
MAX_JPEG_BYTES = 1_000_000
ARDUINO_VENDOR_ID = 0x2341
NICLA_VISION_PRODUCT_IDS = {0x025F, 0x035F, 0x045F, 0x055F}


class CaptureError(RuntimeError):
    """Raised when the board returns an invalid or incomplete frame."""


def available_ports() -> list:
    return sorted(list_ports.comports(), key=lambda port: port.device)


def choose_port(requested_port: str | None) -> str:
    if requested_port:
        return requested_port

    ports = available_ports()
    nicla_ports = [
        port
        for port in ports
        if (
            port.vid == ARDUINO_VENDOR_ID
            and port.pid in NICLA_VISION_PRODUCT_IDS
        )
        or "nicla vision"
        in f"{port.description} {port.manufacturer} {port.product}".lower()
    ]

    if len(nicla_ports) == 1:
        return nicla_ports[0].device

    detected = ", ".join(
        f"{port.device} ({port.description})" for port in ports
    ) or "none"
    raise CaptureError(
        "Could not identify exactly one Nicla Vision serial port automatically. "
        f"Detected ports: {detected}. Pass --port explicitly."
    )


def parse_frame_header(line: bytes) -> tuple[int, int, int]:
    try:
        fields = line.decode("ascii").strip().split()
    except UnicodeDecodeError as exc:
        raise CaptureError("The board returned a non-ASCII frame header") from exc

    if len(fields) != 5 or fields[0] != "FRAME":
        raise CaptureError(f"Invalid frame header: {line!r}")

    try:
        width, height, byte_count = int(fields[1]), int(fields[2]), int(fields[4])
    except ValueError as exc:
        raise CaptureError(f"Invalid numeric value in frame header: {line!r}") from exc

    if fields[3] != EXPECTED_FORMAT:
        raise CaptureError(f"Unsupported pixel format: {fields[3]}")
    if width != 320 or height != 240 or not 0 < byte_count <= MAX_JPEG_BYTES:
        raise CaptureError(
            f"Inconsistent frame dimensions or size: {width}x{height}, {byte_count} bytes"
        )

    return width, height, byte_count


def read_exact(port: serial.Serial, byte_count: int, deadline: float) -> bytes:
    data = bytearray()
    while len(data) < byte_count:
        if time.monotonic() >= deadline:
            raise CaptureError(
                f"Timed out after receiving {len(data)} of {byte_count} bytes"
            )
        chunk = port.read(byte_count - len(data))
        if chunk:
            data.extend(chunk)
    return bytes(data)


def request_frame(port: serial.Serial, timeout: float) -> tuple[int, int, bytes]:
    deadline = time.monotonic() + timeout
    next_request = 0.0
    board_is_busy = False

    while time.monotonic() < deadline:
        now = time.monotonic()
        if not board_is_busy and now >= next_request:
            port.write(b"CAPTURE\n")
            port.flush()
            next_request = now + 1.0

        line = port.readline()
        if not line:
            continue

        stripped = line.strip()
        if stripped == b"BUSY":
            if not board_is_busy:
                print("Board is initializing the camera and capturing...")
            board_is_busy = True
            continue
        if stripped == b"READY":
            print("Board is ready.")
            continue
        if stripped.startswith(b"ERR "):
            raise CaptureError(stripped.decode("ascii", errors="replace"))
        if not stripped.startswith(b"FRAME "):
            continue

        width, height, byte_count = parse_frame_header(line)
        payload = read_exact(port, byte_count, deadline)
        marker = read_exact(port, len(END_MARKER), deadline)
        if marker != END_MARKER:
            raise CaptureError(f"Invalid end marker: {marker!r}")
        return width, height, payload

    raise CaptureError("Timed out waiting for a frame header from the Nicla Vision")


def validate_jpeg(data: bytes) -> None:
    if (
        len(data) < 4
        or not data.startswith(b"\xff\xd8")
        or not data.endswith(b"\xff\xd9")
    ):
        raise CaptureError("The received payload is not a complete JPEG image")


def open_port(port_name: str) -> serial.Serial:
    port = serial.Serial()
    port.port = port_name
    port.baudrate = BAUD_RATE
    port.timeout = 0.25
    port.write_timeout = 2.0
    port.dsrdtr = False
    # Do not use DSR/DTR flow control, but keep the VCP connection asserted.
    # The Nicla's USB_VCP.send() does not emit data while DTR is deasserted.
    port.dtr = True
    port.open()
    return port


def print_ports() -> None:
    ports = available_ports()
    if not ports:
        print("No serial ports detected.")
        return
    for port in ports:
        print(f"{port.device}\t{port.description}")


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="serial port; auto-detected when unambiguous")
    parser.add_argument(
        "--output",
        type=Path,
        default=Path("capture.jpg"),
        help="output JPEG path (default: capture.jpg)",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=10.0,
        help="overall capture timeout in seconds (default: 10)",
    )
    parser.add_argument(
        "--list",
        action="store_true",
        help="list serial ports and exit",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.list:
        print_ports()
        return 0
    if args.timeout <= 0:
        raise CaptureError("--timeout must be greater than zero")

    port_name = choose_port(args.port)
    print(f"Requesting a frame from {port_name}...")
    with open_port(port_name) as port:
        port.reset_input_buffer()
        width, height, jpeg = request_frame(port, args.timeout)

    validate_jpeg(jpeg)
    args.output.write_bytes(jpeg)
    print(f"Saved {width}x{height} image to {args.output}")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (CaptureError, OSError, serial.SerialException) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)

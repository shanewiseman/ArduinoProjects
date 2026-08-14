#!/usr/bin/env python3
"""Receive, display, and optionally JPEG-encode raw Nicla Vision frames."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import struct
import sys
import time

import numpy as np
import serial
from serial.tools import list_ports


MAGIC = b"NRAW"
PROTOCOL_VERSION = 1
MESSAGE_FRAME = 1
MESSAGE_ERROR = 2
PIXEL_FORMAT_RGB565_LE = 1
EXPECTED_WIDTH = 320
EXPECTED_HEIGHT = 240
BYTES_PER_PIXEL = 2
EXPECTED_FRAME_BYTES = EXPECTED_WIDTH * EXPECTED_HEIGHT * BYTES_PER_PIXEL
HEADER = struct.Struct("<4sBBBBHHIII")
BAUD_RATE = 115_200
ARDUINO_VENDOR_ID = 0x2341
NICLA_VISION_PRODUCT_IDS = {0x025F, 0x035F, 0x045F, 0x055F}
DEFAULT_TIMEOUT = 15.0
MAX_PAYLOAD_BYTES = 2_000_000


class StreamError(RuntimeError):
    """Raised when the raw stream is unavailable or malformed."""


@dataclass(frozen=True)
class Packet:
    message_type: int
    pixel_format: int
    flags: int
    width: int
    height: int
    sequence: int
    capture_ms: int
    payload: bytes


@dataclass
class StreamTotals:
    frames: int = 0
    payload_bytes: int = 0
    header_bytes: int = 0
    sequence_drops: int = 0
    previous_sequence: int | None = None
    started_at: float | None = None
    last_report_at: float | None = None
    last_report_frames: int = 0
    last_report_payload: int = 0

    def add(self, packet: Packet, now: float) -> None:
        if self.started_at is None:
            self.started_at = now
            self.last_report_at = now

        if self.previous_sequence is not None:
            expected = (self.previous_sequence + 1) & 0xFFFFFFFF
            missing = (packet.sequence - expected) & 0xFFFFFFFF
            if 0 < missing < 0x80000000:
                self.sequence_drops += missing

        self.previous_sequence = packet.sequence
        self.frames += 1
        self.payload_bytes += len(packet.payload)
        self.header_bytes += HEADER.size

    def report_if_due(self, now: float, force: bool = False) -> str | None:
        if self.last_report_at is None:
            return None
        elapsed = now - self.last_report_at
        if (not force and elapsed < 1.0) or elapsed <= 0:
            return None

        frames = self.frames - self.last_report_frames
        payload = self.payload_bytes - self.last_report_payload
        self.last_report_at = now
        self.last_report_frames = self.frames
        self.last_report_payload = self.payload_bytes
        return (
            f"{frames / elapsed:5.1f} FPS, "
            f"{payload * 8 / elapsed / 1_000_000:6.2f} Mbit/s raw, "
            f"{self.sequence_drops} dropped, {self.frames} frames"
        )


def available_ports() -> list:
    return sorted(list_ports.comports(), key=lambda port: port.device)


def is_nicla_vision(port) -> bool:
    identity = " ".join(
        str(value or "")
        for value in (
            port.description,
            port.manufacturer,
            port.product,
            port.interface,
        )
    ).lower()
    return (
        port.vid == ARDUINO_VENDOR_ID
        and port.pid in NICLA_VISION_PRODUCT_IDS
    ) or "nicla vision" in identity


def stable_linux_port(device: str) -> str:
    by_id = Path("/dev/serial/by-id")
    if not by_id.is_dir():
        return device

    try:
        target = Path(device).resolve(strict=True)
    except OSError:
        return device

    for candidate in sorted(by_id.iterdir()):
        try:
            if candidate.resolve(strict=True) == target:
                return str(candidate)
        except OSError:
            continue
    return device


def describe_port(port) -> str:
    serial_number = f", serial={port.serial_number}" if port.serial_number else ""
    return f"{port.device} ({port.description}{serial_number})"


def choose_port(requested_port: str | None) -> str:
    if requested_port:
        return requested_port

    ports = available_ports()
    nicla_ports = [port for port in ports if is_nicla_vision(port)]
    if len(nicla_ports) == 1:
        return stable_linux_port(nicla_ports[0].device)

    detected = ", ".join(describe_port(port) for port in ports) or "none"
    if not nicla_ports:
        raise StreamError(
            "No Nicla Vision was identified. "
            f"Detected serial ports: {detected}. Use --port if necessary."
        )
    raise StreamError(
        "More than one Nicla Vision was identified. "
        f"Detected serial ports: {detected}. Select one with --port."
    )


def print_ports() -> None:
    ports = available_ports()
    if not ports:
        print("No serial ports detected.")
        return
    for port in ports:
        marker = "Nicla Vision" if is_nicla_vision(port) else "other device"
        print(f"{describe_port(port)} [{marker}]")


def open_port(port_name: str) -> serial.Serial:
    port = serial.Serial()
    port.port = port_name
    port.baudrate = BAUD_RATE
    port.timeout = 0.1
    port.write_timeout = 2.0
    port.dsrdtr = False
    # OpenMV USB_VCP considers the host connected only while DTR is asserted.
    port.dtr = True
    port.open()
    return port


class PacketReader:
    """Length-delimited reader that can recover from stale VCP text/noise."""

    def __init__(self, port: serial.Serial) -> None:
        self.port = port
        self.buffer = bytearray()

    def _fill(self, size: int, deadline: float) -> None:
        while len(self.buffer) < size:
            if time.monotonic() >= deadline:
                raise StreamError(
                    f"Timed out with {len(self.buffer)} of {size} required bytes"
                )
            chunk = self.port.read(min(65_536, size - len(self.buffer)))
            if chunk:
                self.buffer.extend(chunk)

    def _read_available(self, deadline: float) -> None:
        if time.monotonic() >= deadline:
            raise StreamError("Timed out waiting for a raw-frame header")
        # Avoid consuming a continuous stream one byte at a time while still
        # returning promptly when only the beginning of a header has arrived.
        waiting = self.port.in_waiting
        chunk = self.port.read(waiting if waiting else 1)
        if chunk:
            self.buffer.extend(chunk)

    def read_packet(self, timeout: float) -> Packet:
        deadline = time.monotonic() + timeout

        while True:
            marker_at = self.buffer.find(MAGIC)
            if marker_at < 0:
                # Preserve a possible partial marker split across USB reads.
                if len(self.buffer) >= len(MAGIC):
                    del self.buffer[: -(len(MAGIC) - 1)]
                self._read_available(deadline)
                continue

            if marker_at:
                del self.buffer[:marker_at]
            self._fill(HEADER.size, deadline)

            fields = HEADER.unpack_from(self.buffer)
            (
                magic,
                version,
                message_type,
                pixel_format,
                flags,
                width,
                height,
                payload_size,
                sequence,
                capture_ms,
            ) = fields

            valid_header = (
                magic == MAGIC
                and version == PROTOCOL_VERSION
                and message_type in (MESSAGE_FRAME, MESSAGE_ERROR)
                and payload_size <= MAX_PAYLOAD_BYTES
            )
            if not valid_header:
                del self.buffer[0]
                continue

            del self.buffer[: HEADER.size]
            self._fill(payload_size, deadline)
            payload = bytes(self.buffer[:payload_size])
            del self.buffer[:payload_size]
            return Packet(
                message_type=message_type,
                pixel_format=pixel_format,
                flags=flags,
                width=width,
                height=height,
                sequence=sequence,
                capture_ms=capture_ms,
                payload=payload,
            )


def validate_frame(packet: Packet) -> None:
    if packet.message_type == MESSAGE_ERROR:
        detail = packet.payload.decode("utf-8", errors="replace")
        raise StreamError(f"Nicla reported an error: {detail}")
    if packet.pixel_format != PIXEL_FORMAT_RGB565_LE:
        raise StreamError(f"Unsupported Nicla pixel format {packet.pixel_format}")
    if packet.width != EXPECTED_WIDTH or packet.height != EXPECTED_HEIGHT:
        raise StreamError(
            f"Unexpected frame dimensions {packet.width}x{packet.height}"
        )
    expected = packet.width * packet.height * BYTES_PER_PIXEL
    if len(packet.payload) != expected:
        raise StreamError(
            f"Frame {packet.sequence} contains {len(packet.payload)} bytes; "
            f"expected {expected}"
        )


def rgb565le_to_rgb888(packet: Packet) -> bytes:
    """Expand little-endian RGB565 into packed host RGB888 pixels."""

    values = np.frombuffer(packet.payload, dtype="<u2").reshape(
        packet.height, packet.width
    )
    rgb = np.empty((packet.height, packet.width, 3), dtype=np.uint8)
    rgb[..., 0] = ((values >> 11) & 0x1F) * 255 // 31
    rgb[..., 1] = ((values >> 5) & 0x3F) * 255 // 63
    rgb[..., 2] = (values & 0x1F) * 255 // 31
    return rgb.tobytes()


def save_jpeg(packet: Packet, path: Path, quality: int) -> None:
    from PIL import Image

    path.parent.mkdir(parents=True, exist_ok=True)
    rgb = rgb565le_to_rgb888(packet)
    image = Image.frombytes("RGB", (packet.width, packet.height), rgb)
    image.save(path, format="JPEG", quality=quality)


class PygameViewer:
    def __init__(self, scale: int) -> None:
        try:
            import pygame
        except ImportError as exc:
            raise StreamError("pygame is required unless --headless is used") from exc

        self.pygame = pygame
        self.scale = scale
        self.window = None
        self.window_size = None
        self.font = None
        pygame.init()
        pygame.display.set_caption("Nicla Vision Raw USB Stream")

    def poll(self) -> tuple[bool, bool]:
        save_requested = False
        for event in self.pygame.event.get():
            if event.type == self.pygame.QUIT:
                return True, save_requested
            if event.type == self.pygame.KEYDOWN:
                if event.key in (self.pygame.K_ESCAPE, self.pygame.K_q):
                    return True, save_requested
                if event.key == self.pygame.K_s:
                    save_requested = True
        return False, save_requested

    def draw(self, packet: Packet, rgb: bytes, status: str) -> None:
        target_size = (packet.width * self.scale, packet.height * self.scale)
        if self.window is None or self.window_size != target_size:
            self.window = self.pygame.display.set_mode(target_size)
            self.window_size = target_size
            self.font = self.pygame.font.Font(None, max(18, 9 * self.scale))

        surface = self.pygame.image.frombytes(
            rgb, (packet.width, packet.height), "RGB"
        )
        if self.scale != 1:
            surface = self.pygame.transform.scale(surface, target_size)
        self.window.blit(surface, (0, 0))

        label = self.font.render(status, True, (255, 255, 255), (0, 0, 0))
        self.window.blit(label, (6, 6))
        self.pygame.display.flip()

    def close(self) -> None:
        self.pygame.quit()


def run_stream(port: serial.Serial, args: argparse.Namespace) -> StreamTotals:
    reader = PacketReader(port)
    totals = StreamTotals()
    viewer = None if args.headless else PygameViewer(args.scale)
    latest_status = "Waiting for the first raw frame..."
    last_packet = None

    port.reset_input_buffer()
    port.write(b"START\n")
    port.flush()

    try:
        while True:
            close_requested = False
            save_requested = False
            if viewer is not None:
                close_requested, save_requested = viewer.poll()
            if close_requested:
                break

            packet = reader.read_packet(args.timeout)
            # A zero-length frame is the response to PING, not camera data.
            if packet.message_type == MESSAGE_FRAME and not packet.payload:
                continue
            validate_frame(packet)

            now = time.monotonic()
            totals.add(packet, now)
            status = totals.report_if_due(now)
            if status:
                latest_status = status
                print(status)

            rgb = None
            if viewer is not None:
                rgb = rgb565le_to_rgb888(packet)
                viewer.draw(packet, rgb, latest_status)

            if save_requested:
                output = Path("captures") / f"frame-{packet.sequence:010d}.jpg"
                save_jpeg(packet, output, args.jpeg_quality)
                print(f"Saved host-encoded JPEG to {output}")

            last_packet = packet
            if args.frames and totals.frames >= args.frames:
                break
    finally:
        try:
            port.write(b"STOP\n")
            port.flush()
        except (OSError, serial.SerialException):
            pass
        if viewer is not None:
            viewer.close()

    if args.save_last is not None:
        if last_packet is None:
            raise StreamError("No frame was available to save")
        save_jpeg(last_packet, args.save_last, args.jpeg_quality)
        print(f"Saved host-encoded JPEG to {args.save_last}")

    final_status = totals.report_if_due(time.monotonic(), force=True)
    if final_status:
        print(f"Final: {final_status}")
    return totals


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="serial port; auto-detected when unambiguous")
    parser.add_argument("--list", action="store_true", help="list serial ports and exit")
    parser.add_argument(
        "--headless", action="store_true", help="measure frames without a window"
    )
    parser.add_argument(
        "--frames",
        type=int,
        default=0,
        help="stop after this many frames; zero streams until interrupted",
    )
    parser.add_argument(
        "--scale", type=int, default=2, help="integer window scale (default: 2)"
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=DEFAULT_TIMEOUT,
        help=f"per-frame timeout in seconds (default: {DEFAULT_TIMEOUT:g})",
    )
    parser.add_argument(
        "--save-last",
        type=Path,
        help="encode the last received raw frame as this JPEG",
    )
    parser.add_argument(
        "--jpeg-quality",
        type=int,
        default=90,
        help="host JPEG quality used by S/--save-last (default: 90)",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.list:
        print_ports()
        return 0
    if args.frames < 0:
        raise StreamError("--frames cannot be negative")
    if args.scale < 1:
        raise StreamError("--scale must be at least 1")
    if args.timeout <= 0:
        raise StreamError("--timeout must be greater than zero")
    if not 1 <= args.jpeg_quality <= 100:
        raise StreamError("--jpeg-quality must be between 1 and 100")

    port_name = choose_port(args.port)
    print(f"Receiving QVGA RGB565 frames from {port_name}...")
    with open_port(port_name) as port:
        run_stream(port, args)
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nStopped.")
        raise SystemExit(0)
    except (StreamError, OSError, serial.SerialException) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)

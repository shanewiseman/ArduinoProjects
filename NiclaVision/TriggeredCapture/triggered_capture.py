#!/usr/bin/env python3
"""Listen for detection-triggered JPEG images from a Nicla Vision."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
import io
from pathlib import Path
import struct
import sys
import time

import serial
from serial.tools import list_ports


MAGIC = b"NDET"
PROTOCOL_VERSION = 1
MESSAGE_FRAME = 1
MESSAGE_ERROR = 2
MESSAGE_STATUS = 3
PIXEL_FORMAT_JPEG = 2
FLAG_FORCED_TRIGGER = 0x01
HEADER = struct.Struct("<4sBBBBHHIIIHH")
MAX_PAYLOAD_BYTES = 2_000_000
BAUD_RATE = 115_200
ARDUINO_VENDOR_ID = 0x2341
NICLA_VISION_PRODUCT_IDS = {0x025F, 0x035F, 0x045F, 0x055F}


class CaptureError(RuntimeError):
    """Raised when an event packet is unavailable or malformed."""


class ViewerClosed(Exception):
    """Raised internally when the user closes the event viewer."""


@dataclass(frozen=True)
class Packet:
    message_type: int
    pixel_format: int
    flags: int
    width: int
    height: int
    sequence: int
    capture_ms: int
    score_x100: int
    threshold_x100: int
    payload: bytes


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
        raise CaptureError(
            "No Nicla Vision was identified. "
            f"Detected serial ports: {detected}. Use --port if necessary."
        )
    raise CaptureError(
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
    port.dtr = True
    port.open()
    return port


class PacketReader:
    """Length-delimited packet reader with stream resynchronization."""

    def __init__(self, port: serial.Serial, idle_callback=None) -> None:
        self.port = port
        self.buffer = bytearray()
        self.idle_callback = idle_callback

    def _service_idle(self) -> None:
        if self.idle_callback is not None and self.idle_callback():
            raise ViewerClosed

    def _read_available(self, deadline: float | None) -> None:
        self._service_idle()
        if deadline is not None and time.monotonic() >= deadline:
            raise CaptureError("Timed out waiting for a detection event")
        waiting = self.port.in_waiting
        chunk = self.port.read(waiting if waiting else 1)
        if chunk:
            self.buffer.extend(chunk)
        self._service_idle()

    def _fill(self, size: int, deadline: float | None) -> None:
        while len(self.buffer) < size:
            self._read_available(deadline)

    def read_packet(self, timeout: float) -> Packet:
        deadline = None if timeout == 0 else time.monotonic() + timeout

        while True:
            marker_at = self.buffer.find(MAGIC)
            if marker_at < 0:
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
                score_x100,
                threshold_x100,
            ) = fields
            valid = (
                magic == MAGIC
                and version == PROTOCOL_VERSION
                and message_type in (
                    MESSAGE_FRAME,
                    MESSAGE_ERROR,
                    MESSAGE_STATUS,
                )
                and payload_size <= MAX_PAYLOAD_BYTES
            )
            if not valid:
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
                score_x100=score_x100,
                threshold_x100=threshold_x100,
                payload=payload,
            )


def validate_frame(packet: Packet) -> None:
    if packet.pixel_format != PIXEL_FORMAT_JPEG:
        raise CaptureError(f"Unsupported pixel format {packet.pixel_format}")
    if packet.width <= 0 or packet.height <= 0:
        raise CaptureError(
            f"Invalid JPEG dimensions {packet.width}x{packet.height}"
        )
    if not packet.payload.startswith(b"\xff\xd8"):
        raise CaptureError("Frame payload does not begin with a JPEG marker")
    if not packet.payload.endswith(b"\xff\xd9"):
        raise CaptureError("Frame payload does not end with a JPEG marker")


def save_frame(packet: Packet, output_dir: Path) -> Path:
    validate_frame(packet)
    output_dir.mkdir(parents=True, exist_ok=True)
    stem = f"detection_{packet.sequence:06d}_{packet.capture_ms:010d}"
    jpeg_path = output_dir / f"{stem}.jpg"
    jpeg_path.write_bytes(packet.payload)
    return jpeg_path


class PygameViewer:
    """Display the most recently received detection JPEG."""

    STATUS_HEIGHT = 58

    def __init__(self, scale: int) -> None:
        try:
            import pygame
        except ImportError as exc:
            raise CaptureError(
                "pygame is required unless --headless is used"
            ) from exc

        self.pygame = pygame
        self.scale = scale
        self.image_size = (320 * scale, 240 * scale)
        self.window_size = (
            self.image_size[0],
            self.image_size[1] + self.STATUS_HEIGHT,
        )
        pygame.init()
        pygame.display.set_caption("Nicla Vision Detection Events")
        self.window = pygame.display.set_mode(self.window_size)
        self.font = pygame.font.Font(None, 24)
        self.small_font = pygame.font.Font(None, 20)
        self._draw_waiting()

    def _render_footer(self, status: str) -> None:
        top = self.image_size[1]
        self.pygame.draw.rect(
            self.window,
            (18, 18, 18),
            (0, top, self.window_size[0], self.STATUS_HEIGHT),
        )
        label = self.font.render(status, True, (245, 245, 245))
        controls = self.small_font.render(
            "T: force  A: arm  D: disarm  C: calibrate  P: status  Q: close",
            True,
            (180, 205, 230),
        )
        self.window.blit(label, (8, top + 5))
        self.window.blit(controls, (8, top + 32))

    def _draw_waiting(self) -> None:
        self.window.fill((25, 28, 32))
        message = self.font.render(
            "Waiting for a detection event...", True, (230, 230, 230)
        )
        position = message.get_rect(
            center=(self.image_size[0] // 2, self.image_size[1] // 2)
        )
        self.window.blit(message, position)
        self._render_footer("Detector armed")
        self.pygame.display.flip()

    def poll(self) -> tuple[bool, bool, bool, bool, bool, bool]:
        close_requested = False
        trigger_requested = False
        arm_requested = False
        disarm_requested = False
        calibrate_requested = False
        status_requested = False
        for event in self.pygame.event.get():
            if event.type == self.pygame.QUIT:
                close_requested = True
            elif event.type == self.pygame.KEYDOWN:
                if event.key in (self.pygame.K_ESCAPE, self.pygame.K_q):
                    close_requested = True
                elif event.key == self.pygame.K_t:
                    trigger_requested = True
                elif event.key == self.pygame.K_a:
                    arm_requested = True
                elif event.key == self.pygame.K_d:
                    disarm_requested = True
                elif event.key == self.pygame.K_c:
                    calibrate_requested = True
                elif event.key == self.pygame.K_p:
                    status_requested = True
        return (
            close_requested,
            trigger_requested,
            arm_requested,
            disarm_requested,
            calibrate_requested,
            status_requested,
        )

    def draw(self, packet: Packet) -> None:
        validate_frame(packet)
        try:
            image = self.pygame.image.load(
                io.BytesIO(packet.payload), "detection.jpg"
            ).convert()
        except self.pygame.error as exc:
            raise CaptureError(f"Could not decode event JPEG: {exc}") from exc

        if image.get_size() != self.image_size:
            image = self.pygame.transform.smoothscale(image, self.image_size)
        self.window.blit(image, (0, 0))

        kind = (
            "forced"
            if packet.flags & FLAG_FORCED_TRIGGER
            else "detector"
        )
        status = (
            f"Event {packet.sequence} | {kind} | "
            f"score {packet.score_x100 / 100:.2f} | "
            f"JPEG {len(packet.payload) / 1024:.1f} KiB"
        )
        self._render_footer(status)
        self.pygame.display.flip()

    def hold(self, seconds: float) -> None:
        deadline = time.monotonic() + seconds
        while time.monotonic() < deadline:
            close_requested, _, _, _, _, _ = self.poll()
            if close_requested:
                break
            self.pygame.time.wait(20)

    def close(self) -> None:
        self.pygame.quit()


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Receive images emitted by the Nicla example detector."
    )
    parser.add_argument("--port", help="serial device; auto-detected by default")
    parser.add_argument("--list", action="store_true", help="list serial ports")
    parser.add_argument(
        "--count",
        type=int,
        default=0,
        help="events to receive; 0 runs until the viewer closes (default: 0)",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=0,
        help="seconds to wait per event; 0 waits indefinitely (default: 0)",
    )
    parser.add_argument(
        "--output-dir",
        type=Path,
        default=Path("detections"),
        help="directory for received images (default: detections)",
    )
    parser.add_argument(
        "--trigger",
        action="store_true",
        help="force an event immediately after opening the receiver",
    )
    parser.add_argument(
        "--headless",
        action="store_true",
        help="receive without opening the live viewer",
    )
    parser.add_argument(
        "--scale",
        type=int,
        default=3,
        help="viewer scale multiplier (default: 3)",
    )
    parser.add_argument(
        "--no-save",
        action="store_true",
        help="display events without saving JPEG files",
    )
    parser.add_argument(
        "--hold",
        type=float,
        default=0,
        help="keep the final image visible for N seconds after --count",
    )
    return parser.parse_args()


def run(args: argparse.Namespace) -> None:
    if args.count < 0:
        raise CaptureError("--count cannot be negative")
    if args.timeout < 0:
        raise CaptureError("--timeout cannot be negative")
    if args.scale <= 0:
        raise CaptureError("--scale must be positive")
    if args.hold < 0:
        raise CaptureError("--hold cannot be negative")

    port_name = choose_port(args.port)
    print(f"Opening {port_name}")
    received = 0
    viewer = None if args.headless else PygameViewer(args.scale)
    try:
        port = open_port(port_name)
    except Exception:
        if viewer is not None:
            viewer.close()
        raise

    def service_viewer() -> bool:
        if viewer is None:
            return False
        close_requested, trigger, arm, disarm, calibrate, status = viewer.poll()
        if trigger:
            port.write(b"TRIGGER\n")
            port.flush()
            print("Forced trigger requested")
        if arm:
            port.write(b"ARM\n")
            port.flush()
            print("Detector armed")
        if disarm:
            port.write(b"DISARM\n")
            port.flush()
            print("Detector disarmed")
        if calibrate:
            port.write(b"CALIBRATE\n")
            port.flush()
            print("Camera calibration requested; keep the lens uncovered")
        if status:
            port.write(b"PING\n")
            port.flush()
        return close_requested

    try:
        port.reset_input_buffer()
        # When forcing an initial frame, use PING as a ready handshake before
        # sending TRIGGER. Sending ARM and TRIGGER in the same first USB write
        # can race the board's transition into its armed capture loop.
        initial_trigger_pending = args.trigger
        command = b"ARM\nPING\n" if initial_trigger_pending else b"ARM\n"
        port.write(command)
        port.flush()
        reader = PacketReader(port, idle_callback=service_viewer)

        while args.count == 0 or received < args.count:
            packet = reader.read_packet(args.timeout)
            if packet.message_type == MESSAGE_ERROR:
                detail = packet.payload.decode("utf-8", errors="replace")
                raise CaptureError(f"Nicla reported an error: {detail}")
            if packet.message_type == MESSAGE_STATUS:
                detail = packet.payload.decode("utf-8", errors="replace")
                print(f"Nicla status: {detail}")
                if initial_trigger_pending:
                    port.write(b"TRIGGER\n")
                    port.flush()
                    initial_trigger_pending = False
                continue

            validate_frame(packet)
            path = None
            if not args.no_save:
                path = save_frame(packet, args.output_dir)
            if viewer is not None:
                viewer.draw(packet)
            trigger_kind = (
                "forced"
                if packet.flags & FLAG_FORCED_TRIGGER
                else "detector"
            )
            saved = f"Saved {path}" if path is not None else "Displayed event"
            print(
                f"{saved} -- event {packet.sequence}, {trigger_kind}, "
                f"score {packet.score_x100 / 100:.2f}, "
                f"threshold {packet.threshold_x100 / 100:.2f}, "
                f"{len(packet.payload)} JPEG bytes"
            )
            received += 1

            # --trigger is a one-shot device command. Send another command if
            # the caller explicitly requests more than one forced test image.
            if args.trigger and received < args.count:
                port.write(b"TRIGGER\n")
                port.flush()
        if viewer is not None and args.hold:
            viewer.hold(args.hold)
    except ViewerClosed:
        pass
    finally:
        try:
            port.write(b"DISARM\n")
            port.flush()
        except (OSError, serial.SerialException):
            pass
        port.close()
        if viewer is not None:
            viewer.close()


def main() -> int:
    args = parse_args()
    if args.list:
        print_ports()
        return 0

    try:
        run(args)
    except KeyboardInterrupt:
        print("Receiver stopped")
        return 0
    except (CaptureError, OSError, serial.SerialException) as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

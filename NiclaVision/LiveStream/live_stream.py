#!/usr/bin/env python3
"""Display or measure a live Nicla Vision stream over OpenMV Protocol V2."""

from __future__ import annotations

import argparse
from dataclasses import dataclass
from pathlib import Path
import sys
import time

try:
    from openmv import Camera, OMVException
    from serial.tools import list_ports
except ImportError as exc:  # pragma: no cover - exercised before dependencies exist
    print(
        "error: missing host dependencies; run "
        "`.venv/bin/python -m pip install -r requirements.txt`",
        file=sys.stderr,
    )
    raise SystemExit(2) from exc


ARDUINO_VENDOR_ID = 0x2341
NICLA_VISION_PRODUCT_IDS = {0x025F, 0x035F, 0x045F, 0x055F}
DEFAULT_STARTUP_TIMEOUT = 15.0


class StreamError(RuntimeError):
    """Raised when the stream cannot be started or returns invalid data."""


@dataclass
class StreamTotals:
    frames: int = 0
    wire_bytes: int = 0
    started_at: float | None = None
    last_report_at: float | None = None
    last_report_frames: int = 0
    last_report_bytes: int = 0

    def add(self, raw_size: int, now: float) -> None:
        if self.started_at is None:
            self.started_at = now
            self.last_report_at = now
        self.frames += 1
        self.wire_bytes += raw_size

    def report_if_due(self, now: float, force: bool = False) -> str | None:
        if self.last_report_at is None:
            return None
        elapsed = now - self.last_report_at
        if not force and elapsed < 1.0:
            return None
        if elapsed <= 0:
            return None

        frame_delta = self.frames - self.last_report_frames
        byte_delta = self.wire_bytes - self.last_report_bytes
        self.last_report_at = now
        self.last_report_frames = self.frames
        self.last_report_bytes = self.wire_bytes
        return (
            f"{frame_delta / elapsed:5.1f} FPS, "
            f"{byte_delta * 8 / elapsed / 1_000_000:5.2f} Mbit/s, "
            f"{self.frames} frames"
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
    """Return a matching /dev/serial/by-id path when Linux exposes one."""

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


def validate_frame(frame: dict) -> tuple[int, int, bytes, int]:
    try:
        width = int(frame["width"])
        height = int(frame["height"])
        pixels = frame["data"]
        raw_size = int(frame["raw_size"])
    except (KeyError, TypeError, ValueError) as exc:
        raise StreamError(f"OpenMV returned an invalid frame descriptor: {frame!r}") from exc

    expected_size = width * height * 3
    if width <= 0 or height <= 0 or len(pixels) != expected_size:
        raise StreamError(
            "OpenMV returned inconsistent RGB888 data: "
            f"{width}x{height} requires {expected_size} bytes, got {len(pixels)}"
        )
    if raw_size < 0:
        raise StreamError(f"OpenMV returned an invalid wire size: {raw_size}")
    return width, height, pixels, raw_size


class PygameViewer:
    """Small pygame display that imports pygame only when a window is requested."""

    def __init__(self, scale: int) -> None:
        try:
            import pygame
        except ImportError as exc:  # pragma: no cover - openmv normally installs it
            raise StreamError("pygame is required unless --headless is used") from exc

        self.pygame = pygame
        self.scale = scale
        self.window = None
        self.window_size = None
        self.font = None
        pygame.init()
        pygame.display.set_caption("Nicla Vision LiveStream")

    def wants_to_close(self) -> bool:
        for event in self.pygame.event.get():
            if event.type == self.pygame.QUIT:
                return True
            if event.type == self.pygame.KEYDOWN and event.key in (
                self.pygame.K_ESCAPE,
                self.pygame.K_q,
            ):
                return True
        return False

    def draw(self, width: int, height: int, pixels: bytes, status: str) -> None:
        target_size = (width * self.scale, height * self.scale)
        if self.window is None or self.window_size != target_size:
            self.window = self.pygame.display.set_mode(target_size)
            self.window_size = target_size
            self.font = self.pygame.font.Font(None, max(18, 9 * self.scale))

        frame_surface = self.pygame.image.frombytes(pixels, (width, height), "RGB")
        if self.scale != 1:
            frame_surface = self.pygame.transform.scale(frame_surface, target_size)
        self.window.blit(frame_surface, (0, 0))

        label = self.font.render(status, True, (255, 255, 255), (0, 0, 0))
        self.window.blit(label, (6, 6))
        self.pygame.display.flip()

    def close(self) -> None:
        self.pygame.quit()


def run_stream(camera: Camera, args: argparse.Namespace) -> StreamTotals:
    camera.streaming(True)

    viewer = None if args.headless else PygameViewer(args.scale)
    totals = StreamTotals()
    waiting_since = time.monotonic()
    latest_status = "Waiting for first frame..."
    stdout_buffer = ""
    board_diagnostics = ""

    try:
        while True:
            if viewer is not None and viewer.wants_to_close():
                break

            # Read stdout directly so startup exceptions are visible without
            # depending on asynchronous event timing.
            output = camera.read_stdout()
            if output:
                board_diagnostics = (board_diagnostics + output)[-4096:]
                stdout_buffer += output
                while "\n" in stdout_buffer:
                    line, stdout_buffer = stdout_buffer.split("\n", maxsplit=1)
                    line = line.rstrip("\r")
                    if line.startswith("STREAM "):
                        print(line)

            # The official CLI polls read_frame() on every iteration. Channel
            # status is useful for stdout/custom channels, but some firmware
            # builds do not assert the stream-ready status bit consistently.
            frame = camera.read_frame()
            if frame is None:
                if (
                    totals.frames == 0
                    and time.monotonic() - waiting_since > args.startup_timeout
                ):
                    diagnostic = board_diagnostics.strip()
                    detail = f"; board output: {diagnostic}" if diagnostic else ""
                    raise StreamError(
                        f"No frame arrived within {args.startup_timeout:g} seconds"
                        f"{detail}"
                    )
                time.sleep(0.002)
                continue
            width, height, pixels, raw_size = validate_frame(frame)

            now = time.monotonic()
            totals.add(raw_size, now)
            report = totals.report_if_due(now)
            if report:
                latest_status = report
                print(report)

            if viewer is not None:
                viewer.draw(width, height, pixels, latest_status)

            if args.frames and totals.frames >= args.frames:
                break
    finally:
        if viewer is not None:
            viewer.close()
        camera.streaming(False)

    final_report = totals.report_if_due(time.monotonic(), force=True)
    if final_report:
        print(f"Final: {final_report}")
    return totals


def parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--port", help="serial port; auto-detected when unambiguous")
    parser.add_argument("--list", action="store_true", help="list serial ports and exit")
    parser.add_argument(
        "--scale",
        type=int,
        default=2,
        help="integer window scale (default: 2)",
    )
    parser.add_argument(
        "--headless",
        action="store_true",
        help="receive and measure frames without opening a window",
    )
    parser.add_argument(
        "--frames",
        type=int,
        default=0,
        help="stop after this many frames; zero streams until interrupted",
    )
    parser.add_argument(
        "--timeout",
        type=float,
        default=2.0,
        help="OpenMV protocol operation timeout in seconds (default: 2)",
    )
    parser.add_argument(
        "--startup-timeout",
        type=float,
        default=DEFAULT_STARTUP_TIMEOUT,
        help="seconds to wait for the first frame (default: 15)",
    )
    return parser.parse_args()


def main() -> int:
    args = parse_args()
    if args.list:
        print_ports()
        return 0
    if args.scale <= 0:
        raise StreamError("--scale must be greater than zero")
    if args.frames < 0:
        raise StreamError("--frames cannot be negative")
    if args.timeout <= 0 or args.startup_timeout <= 0:
        raise StreamError("timeouts must be greater than zero")
    try:
        import PIL  # noqa: F401
    except ImportError as exc:
        raise StreamError(
            "Pillow is required to decode the JPEG stream; "
            "install this project's requirements"
        ) from exc

    port = choose_port(args.port)
    print(f"Connecting to Nicla Vision at {port}...")

    # This viewer polls stdout and frame buffers directly. Disabling asynchronous
    # events also avoids an openmv 1.0.7 race where an event may arrive before
    # the host has populated its channel table.
    with Camera(port, timeout=args.timeout, events=False) as camera:
        version = camera.version()
        firmware_version = ".".join(str(value) for value in version["firmware_version"])
        print(f"OpenMV firmware {firmware_version}")

        print("Starting JPEG stream; press Q or Escape to stop.")
        totals = run_stream(camera, args)

    if totals.frames == 0:
        raise StreamError("The stream ended without receiving a frame")
    return 0


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except KeyboardInterrupt:
        print("\nStream stopped.")
        raise SystemExit(0)
    except (StreamError, OMVException, OSError) as exc:
        print(f"error: {exc}", file=sys.stderr)
        raise SystemExit(1)

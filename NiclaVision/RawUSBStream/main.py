"""Stream raw QVGA RGB565 frames from a Nicla Vision over USB VCP.

This deliberately bypasses the OpenMV preview protocol and its 32 KiB stream
framebuffer. Each frame is held in the application framebuffer until the fixed
binary header and complete RGB565 payload have been sent.
"""

import struct
import time

import csi
from pyb import USB_VCP


MAGIC = b"NRAW"
PROTOCOL_VERSION = 1
MESSAGE_FRAME = 1
MESSAGE_ERROR = 2
PIXEL_FORMAT_NONE = 0
PIXEL_FORMAT_RGB565_LE = 1
WIDTH = 320
HEIGHT = 240
BYTES_PER_PIXEL = 2
FRAME_BYTES = WIDTH * HEIGHT * BYTES_PER_PIXEL
HEADER_FORMAT = "<4sBBBBHHIII"
MAX_COMMAND_BYTES = 32
SEND_TIMEOUT_MS = 10000


usb = USB_VCP()
# The command channel is textual, but arbitrary bytes may be present while a
# host reconnects. Never interpret byte 0x03 as a MicroPython interrupt.
usb.setinterrupt(-1)

camera = None
stream_enabled = False
sequence = 0
receive_buffer = bytearray()


def send_all(data, timeout_ms=SEND_TIMEOUT_MS):
    """Send a buffer completely, handling partial USB_VCP writes."""

    view = memoryview(data)
    offset = 0
    while offset < len(view):
        sent = usb.send(view[offset:], timeout=timeout_ms)
        if not sent:
            raise OSError("USB send timed out")
        offset += sent


def send_packet_header(message_type, pixel_format, width, height, payload_size,
                       frame_sequence, capture_ms):
    header = struct.pack(
        HEADER_FORMAT,
        MAGIC,
        PROTOCOL_VERSION,
        message_type,
        pixel_format,
        0,  # Flags reserved for future protocol revisions.
        width,
        height,
        payload_size,
        frame_sequence,
        capture_ms,
    )
    send_all(header)


def send_error(message):
    payload = str(message).encode()
    send_packet_header(
        MESSAGE_ERROR,
        PIXEL_FORMAT_NONE,
        0,
        0,
        len(payload),
        sequence,
        time.ticks_ms() & 0xFFFFFFFF,
    )
    send_all(payload)


def initialize_camera():
    global camera

    if camera is not None:
        return

    candidate = csi.CSI()
    candidate.reset()
    candidate.pixformat(csi.RGB565)
    candidate.framesize(csi.QVGA)
    # Let automatic exposure and white balance settle before frame zero.
    candidate.snapshot(time=2000)
    camera = candidate


def handle_command(command):
    global stream_enabled

    command = command.strip().upper()
    if command == b"START":
        stream_enabled = True
    elif command == b"STOP":
        stream_enabled = False
    elif command == b"PING":
        # A zero-length frame-like header confirms that the protocol is alive
        # without mixing diagnostic text into the binary stream.
        send_packet_header(
            MESSAGE_FRAME,
            PIXEL_FORMAT_RGB565_LE,
            WIDTH,
            HEIGHT,
            0,
            sequence,
            time.ticks_ms() & 0xFFFFFFFF,
        )


def poll_commands():
    global receive_buffer

    incoming = usb.read() if usb.any() else None
    if not incoming:
        return

    receive_buffer.extend(incoming)
    while True:
        newline = receive_buffer.find(b"\n")
        if newline < 0:
            break
        command = bytes(receive_buffer[:newline])
        receive_buffer = bytearray(receive_buffer[newline + 1:])
        handle_command(command)

    if len(receive_buffer) > MAX_COMMAND_BYTES:
        receive_buffer = bytearray()


def capture_and_send():
    global sequence

    frame = camera.snapshot()
    payload = frame.bytearray()
    if len(payload) != FRAME_BYTES:
        raise ValueError("unexpected framebuffer size: %d" % len(payload))

    capture_ms = time.ticks_ms() & 0xFFFFFFFF
    send_packet_header(
        MESSAGE_FRAME,
        PIXEL_FORMAT_RGB565_LE,
        WIDTH,
        HEIGHT,
        len(payload),
        sequence,
        capture_ms,
    )
    # payload is a zero-copy view of the application framebuffer. Do not call
    # snapshot() again until send_all() returns.
    send_all(payload)
    sequence = (sequence + 1) & 0xFFFFFFFF


while True:
    if not usb.isconnected():
        stream_enabled = False
        receive_buffer = bytearray()
        time.sleep_ms(10)
        continue

    try:
        poll_commands()
        if not stream_enabled:
            time.sleep_ms(2)
            continue

        if camera is None:
            try:
                initialize_camera()
            except Exception as exc:
                stream_enabled = False
                send_error("camera initialization failed: %r" % exc)
                continue

        capture_and_send()
        # STOP takes effect between complete frames, never in the middle of a
        # framebuffer payload.
        poll_commands()
    except OSError:
        # A host disconnect or stalled USB reader must release the current
        # frame and return the script to its command-waiting state.
        stream_enabled = False
    except Exception as exc:
        stream_enabled = False
        try:
            send_error("stream failed: %r" % exc)
        except Exception:
            pass

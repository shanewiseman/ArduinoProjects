"""Send a JPEG image only when an example detection is triggered.

This OpenMV/MicroPython script runs on the Nicla Vision. It continuously
examines a center region of each camera frame, but sends no image until it sees
a cover-then-uncover brightness transition. The triggering frame is then JPEG
compressed on the Nicla and emitted over the USB virtual serial port.

Replace example_detection() with the real detector while retaining the
capture_and_send() boundary.
"""

import struct
import time

import csi
from pyb import USB_VCP


MAGIC = b"NDET"
PROTOCOL_VERSION = 1
MESSAGE_FRAME = 1
MESSAGE_ERROR = 2
MESSAGE_STATUS = 3
PIXEL_FORMAT_NONE = 0
PIXEL_FORMAT_JPEG = 2
FLAG_FORCED_TRIGGER = 0x01

WIDTH = 320
HEIGHT = 240
JPEG_QUALITY = 75
CAMERA_SETTLE_TIME_MS = 3000
CAMERA_LOCK_SETTLE_MS = 250

# magic, version, message, pixel format, flags, width, height, payload bytes,
# event sequence, capture milliseconds, detector score x100, threshold x100
HEADER_FORMAT = "<4sBBBBHHIIIHH"
MAX_COMMAND_BYTES = 48
SEND_TIMEOUT_MS = 10000

# The demonstration detector measures perceptual brightness (L mean, 0..100)
# in the center half of the image. It first latches a dark, covered state, then
# requires both a normal uncovered level and a rapid one-frame rise. This is
# less sensitive to the camera's gradual automatic-exposure adjustments.
DETECTION_ROI = (80, 60, 160, 120)
COVER_L_MEAN_MAX = 25
UNCOVER_L_MEAN_MIN = 35
MIN_TOTAL_L_RISE = 12
MIN_FRAME_L_RISE = 8


usb = USB_VCP()
usb.setinterrupt(-1)

camera = None
camera_settings = None
armed = False
cover_seen = False
covered_min_score = 101
last_score = 0
frames_inspected = 0
event_sequence = 0
receive_buffer = bytearray()


def send_all(data, timeout_ms=SEND_TIMEOUT_MS):
    """Send an entire buffer while handling partial USB VCP writes."""

    view = memoryview(data)
    offset = 0
    while offset < len(view):
        sent = usb.send(view[offset:], timeout=timeout_ms)
        if not sent:
            raise OSError("USB send timed out")
        offset += sent


def send_header(message_type, pixel_format, flags, width, height,
                payload_size, sequence, capture_ms, score_x100=0,
                threshold_x100=0):
    send_all(struct.pack(
        HEADER_FORMAT,
        MAGIC,
        PROTOCOL_VERSION,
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
    ))


def send_text_packet(message_type, text):
    payload = str(text).encode()
    send_header(
        message_type,
        PIXEL_FORMAT_NONE,
        0,
        0,
        0,
        len(payload),
        event_sequence,
        time.ticks_ms() & 0xFFFFFFFF,
    )
    send_all(payload)


def initialize_camera(force=False):
    """Auto-adjust once, then hold the GC2145 AEC and AWB state."""

    global camera, camera_settings

    if camera is not None and not force:
        return

    candidate = camera if camera is not None else csi.CSI()
    candidate.reset()
    candidate.pixformat(csi.RGB565)
    candidate.framesize(csi.QVGA)

    # The GC2145 starts with its automatic controls enabled. Let them converge
    # against the uncovered startup scene, then disable further updates. The
    # OpenMV GC2145 driver can hold AEC/AWB but does not expose numeric
    # exposure/gain readback or a separate auto-gain control.
    candidate.snapshot(time=CAMERA_SETTLE_TIME_MS)
    candidate.auto_exposure(False)
    candidate.auto_whitebal(False)
    candidate.snapshot(time=CAMERA_LOCK_SETTLE_MS)

    camera_settings = True
    camera = candidate


def send_status():
    if camera_settings is None:
        settings = "camera=uninitialized"
    else:
        settings = "locked=1 aec=held awb=held numeric_readback=unsupported"

    state = "awaiting_uncover" if cover_seen else "awaiting_cover"
    send_text_packet(
        MESSAGE_STATUS,
        "armed=%d state=%s score=%d covered_min=%d "
        "cover_max=%d uncover_min=%d frames=%d %s" % (
            1 if armed else 0,
            state,
            last_score,
            covered_min_score,
            COVER_L_MEAN_MAX,
            UNCOVER_L_MEAN_MIN,
            frames_inspected,
            settings,
        ),
    )


def example_detection(frame):
    """Return (triggered, score) for a cover-then-uncover example.

    The score is the OpenMV LAB L-channel mean for DETECTION_ROI. A dark frame
    arms the transition. A later rapid rise to the uncovered range triggers
    once, after which another covered frame is required.
    """

    global cover_seen, covered_min_score, last_score, frames_inspected

    # OpenMV 5 statistics are attribute tuples; l_mean is a value, not a
    # zero-argument method.
    score = measure_brightness(frame)
    previous_score = last_score
    last_score = score
    frames_inspected += 1

    if not cover_seen:
        if score <= COVER_L_MEAN_MAX:
            cover_seen = True
            covered_min_score = score
        return False, score

    if score < covered_min_score:
        covered_min_score = score

    total_rise = score - covered_min_score
    frame_rise = score - previous_score
    if (score >= UNCOVER_L_MEAN_MIN
            and total_rise >= MIN_TOTAL_L_RISE
            and frame_rise >= MIN_FRAME_L_RISE):
        cover_seen = False
        covered_min_score = 101
        return True, score

    return False, score


def measure_brightness(frame):
    """Return the detector ROI's LAB L-channel mean without changing state."""

    return frame.get_statistics(roi=DETECTION_ROI).l_mean


def capture_and_send(frame, score, forced=False):
    """Compress and send the already-captured frame that caused detection."""

    global event_sequence

    jpeg = frame.compress(quality=JPEG_QUALITY)
    payload = jpeg.bytearray()
    if len(payload) < 4 or payload[0] != 0xFF or payload[1] != 0xD8:
        raise ValueError("camera did not produce a JPEG image")

    flags = FLAG_FORCED_TRIGGER if forced else 0
    capture_ms = time.ticks_ms() & 0xFFFFFFFF
    send_header(
        MESSAGE_FRAME,
        PIXEL_FORMAT_JPEG,
        flags,
        WIDTH,
        HEIGHT,
        len(payload),
        event_sequence,
        capture_ms,
        min(65535, max(0, int(score * 100))),
        UNCOVER_L_MEAN_MIN * 100,
    )
    # This is a zero-copy view of the compressed image. Do not request another
    # snapshot until the complete JPEG payload has been sent.
    send_all(payload)
    event_sequence = (event_sequence + 1) & 0xFFFFFFFF


def handle_command(command):
    global armed, cover_seen, covered_min_score
    global last_score, frames_inspected

    command = command.strip().upper()
    if command == b"ARM":
        cover_seen = False
        covered_min_score = 101
        last_score = 0
        frames_inspected = 0
        armed = True
    elif command == b"DISARM":
        armed = False
    elif command == b"TRIGGER":
        # Capture synchronously so a host-issued transport test cannot be
        # cleared by a USB connection-state transition before the next loop.
        initialize_camera()
        frame = camera.snapshot()
        score = measure_brightness(frame)
        last_score = score
        frames_inspected += 1
        capture_and_send(frame, score, forced=True)
    elif command == b"CALIBRATE":
        # The lens should be uncovered and the target lighting stable while
        # this blocking three-second calibration runs.
        initialize_camera(force=True)
        cover_seen = False
        covered_min_score = 101
        last_score = 0
        frames_inspected = 0
        send_status()
    elif command == b"PING":
        send_status()
    elif command:
        send_text_packet(MESSAGE_ERROR, "unknown command")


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
        send_text_packet(MESSAGE_ERROR, "command too long")


# Perform one startup calibration even when no host is connected. If camera
# initialization fails, an ARM command will retry and report the error through
# the normal packet protocol.
try:
    initialize_camera()
except Exception:
    camera = None
    camera_settings = None


while True:
    if not usb.isconnected():
        armed = False
        cover_seen = False
        covered_min_score = 101
        last_score = 0
        frames_inspected = 0
        receive_buffer = bytearray()
        time.sleep_ms(10)
        continue

    try:
        poll_commands()
        if not armed:
            time.sleep_ms(2)
            continue

        try:
            initialize_camera()
        except Exception as exc:
            armed = False
            send_text_packet(
                MESSAGE_ERROR,
                "camera initialization failed: %r" % exc,
            )
            continue

        frame = camera.snapshot()
        detected, score = example_detection(frame)

        if detected:
            capture_and_send(frame, score)

        # Commands are handled between complete captures and transmissions.
        poll_commands()
    except OSError:
        armed = False
    except Exception as exc:
        armed = False
        try:
            send_text_packet(MESSAGE_ERROR, "detection loop failed: %r" % exc)
        except Exception:
            pass

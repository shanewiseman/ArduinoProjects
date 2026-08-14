"""Nicla Vision OpenMV/MicroPython firmware for one-shot USB image capture."""

import time

import csi
from pyb import USB_VCP


JPEG_QUALITY = 50
MAX_COMMAND_BYTES = 32
END_MARKER = b"\nEND\n"


usb = USB_VCP()
# The protocol carries binary data. Do not interpret a 0x03 byte as Ctrl-C.
usb.setinterrupt(-1)

camera = None
camera_error = None

def send_all(data, timeout_ms=10000):
    view = memoryview(data)
    offset = 0
    while offset < len(view):
        sent = usb.send(view[offset:], timeout=timeout_ms)
        if not sent:
            raise OSError("USB send timed out")
        offset += sent


def send_line(text):
    send_all((text + "\n").encode())


def initialize_camera():
    global camera, camera_error

    if camera is not None:
        return True
    if camera_error is not None:
        return False

    try:
        camera = csi.CSI()
        camera.reset()
        camera.pixformat(csi.RGB565)
        camera.framesize(csi.QVGA)
        # Discard settling frames so the requested image is exposed well.
        camera.snapshot(time=2000)
    except Exception as exc:
        camera = None
        camera_error = repr(exc)

    return camera is not None


def send_status():
    if not initialize_camera():
        send_line("ERR camera_not_ready %s" % camera_error)
    else:
        send_line("READY")


def capture_and_send():
    send_line("BUSY")
    if not initialize_camera():
        send_status()
        return

    try:
        frame = camera.snapshot()
        jpeg = frame.compress(quality=JPEG_QUALITY)
    except Exception as exc:
        send_line("ERR capture_failed %s" % repr(exc))
        return

    send_line("FRAME 320 240 JPEG %d" % len(jpeg))
    send_all(jpeg)
    send_all(END_MARKER)


def handle_command(command):
    command = command.strip().upper()
    if command == b"CAPTURE":
        capture_and_send()
    elif command == b"PING":
        send_status()
    elif command:
        send_line("ERR unknown_command")


receive_buffer = bytearray()
connection_announced = False

while True:
    connected = usb.isconnected()
    if connected and not connection_announced:
        send_line("READY")
        connection_announced = True
    elif not connected:
        connection_announced = False

    incoming = usb.read() if usb.any() else None
    if incoming:
        receive_buffer.extend(incoming)

        while True:
            newline = receive_buffer.find(b"\n")
            if newline < 0:
                break
            command = bytes(receive_buffer[:newline])
            receive_buffer = bytearray(receive_buffer[newline + 1 :])
            handle_command(command)

        if len(receive_buffer) > MAX_COMMAND_BYTES:
            receive_buffer = bytearray()
            send_line("ERR command_too_long")

    time.sleep_ms(5)

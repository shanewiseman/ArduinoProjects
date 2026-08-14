"""Nicla Vision OpenMV/MicroPython firmware for continuous USB streaming."""

import csi


SETTLE_TIME_MS = 2000


# stream=True makes this camera the source for the OpenMV Protocol V2 preview
# channel. Frames are transferred only while a host enables that channel.
camera = csi.CSI(stream=True)
camera.reset()
camera.pixformat(csi.RGB565)
camera.framesize(csi.QVGA)

# Allow automatic exposure and white balance to settle before publishing frames.
camera.snapshot(time=SETTLE_TIME_MS)

while True:
    camera.snapshot()

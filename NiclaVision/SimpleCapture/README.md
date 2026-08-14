# Nicla Vision MicroPython image capture

This demo uses OpenMV's MicroPython firmware to acquire a 320x240 color image
from the Nicla Vision's onboard GC2145 camera. The board compresses the frame as
JPEG, transfers it over its USB virtual serial port, and the host saves it as
`capture.jpg`.

## 1. Load OpenMV firmware and deploy `main.py`

Install OpenMV IDE and connect the Nicla Vision. If the board still contains an
Arduino sketch, let OpenMV IDE install the current OpenMV 5.0 firmware. If the
board is not detected, double-tap its reset button to enter the bootloader and
connect again.

Open this project's `main.py` in OpenMV IDE, then use:

1. **Tools > Save open script to OpenMV Cam (as main.py)**
2. **Tools > Reset OpenMV Cam**

The script is then stored on the board and starts at each cold boot. Disconnect
OpenMV IDE before running the host acquisition script; the IDE and the script
cannot control the same USB interface at the same time.

You can also copy `main.py` to the root of the Nicla's mounted OpenMV flash
drive. Eject the drive cleanly and reset the board afterward.

## 2. Acquire an image on the host

Install the only host dependency:

```sh
python3 -m pip install -r requirements.txt
```

List serial ports if needed, then request one frame:

```sh
python3 capture_image.py --list
python3 capture_image.py --port /dev/ttyACM0 --output capture.jpg
```

When exactly one attached device is identified as a Nicla Vision, `--port` can
be omitted:

```sh
python3 capture_image.py --output capture.jpg
```

On Windows, use a port such as `COM5` instead of `/dev/ttyACM0`.

## USB protocol

The host sends `CAPTURE\n`. The MicroPython firmware replies with a line such as
`FRAME 320 240 JPEG 12345`, followed by exactly that many JPEG bytes and the
marker `\nEND\n`. It also accepts `PING\n` and responds with `READY` once the
camera is initialized.

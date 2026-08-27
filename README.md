# Magic Mouse ESP32 controller

ESP32-S3 firmware for adding capacitive scrolling, left/right click detection,
and phone-controlled DPI selection to a mouse PCB.

## Hardware

The PlatformIO target is an Adafruit QT Py ESP32-S3 (4 MB flash, 2 MB PSRAM).

| Function | ESP32 pin |
| --- | ---: |
| Scroll encoder A | GPIO12 |
| Scroll encoder B | GPIO13 |
| Left click output | GPIO17 |
| Right click output | GPIO18 |
| Physical click input | GPIO39 |
| DPI output | GPIO41 |
| Right touch pads, front to back | GPIO6, 5, 4, 3, 2 |
| Left touch pads, front to back | GPIO7, 8, 9, 10, 11 |

Connect ESP32 GND to the mouse PCB battery negative. Connect GPIO41 to the
signal side of the original DPI button, not the side already connected to
ground.

The mouse PCB operates at approximately 1.5 V. Mouse control outputs must only
pull their signal low and then return to input mode. Never drive these lines
HIGH from the ESP32, because that would apply 3.3 V to the mouse PCB.

## Building and uploading

Open this directory as a PlatformIO project, connect the board, then use the
PlatformIO **Upload** action. The serial monitor runs at 115200 baud.

From a terminal with PlatformIO available:

```powershell
pio run
pio run -e adafruit_qtpy_esp32s3_n4r2 --target upload
pio device monitor --baud 115200
```

### Wireless firmware uploads (OTA)

The board must receive the OTA-enabled firmware by USB once. After that:

1. Keep the mouse powered and connect the computer to `MagicMouse-DPI` using
   the Wi-Fi password `magicmouse`.
2. Run:

   ```powershell
   pio run -e ota --target upload
   ```

The uploader connects directly to `192.168.4.1` and uses the OTA password
`magicmouse-update`. To change it, update both `--auth` in `platformio.ini`
and the `OTA_PASSWORD` build definition described in `src/OtaUpdate.cpp`.

On Windows, remain connected to `MagicMouse-DPI` even though it has no
internet. The ESP32 connects back to the computer on TCP port 3233 during an
upload, so Windows Firewall must allow inbound TCP 3233 on that network. The
fixed port is configured by `--host_port=3233` in `platformio.ini`.

OTA uses the board's two 1408 KB application slots. A new image is written to
the inactive slot and selected only after a complete, valid upload. If Wi-Fi
drops, the password is wrong, or the upload is cancelled, reset the mouse and
retry; the previous firmware is not overwritten. Do not remove power during
the final verification/restart, and keep USB available as the recovery method.

The compiled firmware must remain below the 1408 KB per-slot limit. PlatformIO
checks this at build time and refuses an oversized image before uploading.

Do not touch the mouse during the short capacitive-pad calibration at startup.

## DPI control from a phone

After startup, the ESP32 creates its own Wi-Fi network:

- Network: `MagicMouse-DPI`
- Password: `magicmouse`
- Control page: `http://192.168.4.1/`

If the phone warns that the network has no internet, choose to remain
connected. Disable mobile data temporarily if the phone keeps switching away
from the mouse network.

The page offers 800, 1200, 1600, and 2400 DPI presets. The PCB exposes no DPI
feedback, so the firmware assumes it powers up at 800 DPI and tracks subsequent
pulses. Change `DPI_VALUES` and `currentDpiIndex` in
`src/DpiWebControl.cpp` if the PCB uses a different sequence or default.

## Controls

- Moving one finger along either pad column generates smooth scroll encoder
  steps. Each gesture locks to the side that begins moving to reduce jitter.
- Pressing the physical shell button produces a right click only when the
  front-right pads clearly dominate. Ambiguous touches default to left click.
- Selecting a DPI preset sends the required number of 100 ms low pulses to the
  original DPI-button signal.

## Tuning

The main touch and click settings are near the top of `src/main.cpp`:

- `RIGHT_CLICK_THRESHOLD`, `RIGHT_CLICK_MARGIN`, and `RIGHT_CLICK_RATIO`
  control right-click detection.
- `SCROLL_FILTER_ALPHA` controls position smoothing.
- `SCROLL_STEP_DISTANCE` controls the finger travel required per scroll step.
- `SCROLL_START_DISTANCE` controls how far a finger moves before a gesture
  begins.
- `SCROLL_SIDE_THRESHOLD` controls the minimum touch strength for scrolling.
- Set `PRINT_PAD_VALUES` to `true` when collecting readings for calibration.

Increase `SCROLL_STEP_DISTANCE` for slower, steadier scrolling or decrease it
for more responsive scrolling.

## Project layout

- `src/main.cpp`: touch sensing, click detection, and scrolling
- `src/DpiWebControl.cpp`: Wi-Fi access point, web UI, and DPI pulses
- `include/DpiWebControl.h`: DPI web-control interface
- `src/OtaUpdate.cpp`: password-protected wireless firmware updates
- `include/OtaUpdate.h`: OTA interface
- `platformio.ini`: board and build configuration

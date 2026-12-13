# WOCI/WOCI OS

WOCI/WOCI OS is a firmware for an ESP32-S3 watch-style device using ESP-IDF and LVGL.
WOCI/WOCI is a privacy-first OS for the ESP32-S3 Elecrow CrowPanel 2.01-inch watch display.

## Technology and implementation

The OS is primarily written in **C**. The firmware uses:

- **ESP-IDF** for ESP32-S3 startup, NVS, networking, Wi-Fi, HTTP, Bluetooth HID, timers, peripherals, and flash partitioning
- **FreeRTOS** for tasks and the firmware event loop
- **LVGL** for the display, touch UI, widgets, fonts, menus, timers, and animations
- **CMake** for ESP-IDF project configuration and component compilation
- **JavaScript (ES modules)** for the optional repository overview Canvas extension in `.github/extensions/repository-overview`
- **Shell scripts** for the local ESP-IDF environment setup

The application source is organized under `main/` as C and header modules for board hardware, display, touch, input, settings, networking, weather, RTC, Bluetooth HID, the OS shell, and individual apps.

The project is created for the **ESP32-S3R8 Elecrow CrowPanel 2.01-inch HMI** (240x296 GC9309 IPS display). The project version is `0.1`, and it targets ESP-IDF 5.5 with a 16 MB flash layout.

## Hardware

- ESP32-S3R8
- Elecrow CrowPanel 2.01-inch HMI
- GC9309 240x296 IPS display
- AXS5106L touch controller
- PCF8563 real-time clock
- Rotary encoder and push button
- Battery ADC and vibration motor

The board pin map is defined in `main/board.h`.

## Included applications

- Home screen with clock, date, weather, battery, Wi-Fi, and Bluetooth status
- Clock with timer and alarm controls
- Settings for brightness, timezone, sleep timeout, vibration, weather location, Wi-Fi, and Bluetooth
- Wi-Fi scan, connection, credential entry, and stored credential management
- Weather display and location selection
- Bluetooth media controls
- Bluetooth remote-camera shutter controls
- BLE HID pairing and connection support

## Requirements

- ESP-IDF 5.5 or a compatible ESP32-S3 toolchain
- Python environment managed by ESP-IDF
- 16 MB flash target

The repository includes `env.sh` for this workspace. A normal ESP-IDF setup can also activate the toolchain before running the commands below.

## Build

```sh
source ./env.sh
idf.py build
```

## Flash

Connect the device over USB and determine its serial port.

```sh
source ./env.sh
idf.py -p /dev/ttyUSB0 flash monitor
```

Replace `/dev/ttyUSB0` with the device's actual serial port.

The existing `build/flash_args.in` and `build/flasher_args.json` are generated outputs; use `idf.py flash` for a reproducible flash workflow.

## Controls

- Rotate the encoder to move through lists.
- Press the encoder to confirm or activate the selected item.
- Press the BOOT button to go Home or leave the current app.
- Tap supported LVGL controls when touch input is available.

## Configuration

Settings are stored in NVS. Use the Settings app to configure brightness, timezone, sleep timeout, vibration, and weather location.

Wi-Fi credentials and settings should be configured on the device through the Wi-Fi app.

## Verification

After flashing, verify at minimum:

1. Splash screen appears and the Home screen opens.
2. Display, touch, encoder, encoder button, and BOOT button respond.
3. Clock and RTC survive a reset.
4. Wi-Fi scanning and connection work.
5. Weather refresh works after a Wi-Fi connection.
6. BLE HID pairing and Bluetooth media or camera controls work.
7. Settings persist after reboot.
8. Sleep and wake return to a usable Home screen.

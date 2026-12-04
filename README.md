# StickS3 File Hub

Wi-Fi file manager firmware for **M5Stack StickS3**. The device creates a password-protected local Wi-Fi access point. Connect a phone to **StickS3-FileManager**, then open **http://192.168.4.1**.

## Features

- Separate **microSD** and **internal LittleFS** storage views.
- Upload files from a phone to either storage and download files to the phone.
- Preview supported text, image, audio, video and PDF files directly in the phone browser.
- Package selected files (and files inside selected folders) into one ZIP download on the phone.
- Create folders, rename files, recursively delete selected folders and select multiple items.
- Copy or move files and folders between microSD and internal flash. Folder transfers are recursive and streamed in small chunks.
- Visual storage-usage meters, file/folder counters, file-type badges, list/card layouts, sorting and file/folder filters.
- Server-side search across the entire current folder, with pagination for folders containing more than 100 entries.
- Multi-file upload queue with total progress, per-file progress, continued uploads after an individual failure and a final success/error summary.
- Responsive mobile interface with clickable breadcrumbs and selection-aware bulk actions.
- Compact StickS3 screen with SSID, Wi-Fi password, IP address and storage state.
- Persistent Wi-Fi password stored in NVS.
- No automatic LittleFS format on mount failure.

## Hardware

StickS3 does **not** have a built-in microSD slot. An external SPI microSD reader is required. The default Hat2 GPIO mapping is documented in [docs/HARDWARE.md](docs/HARDWARE.md). Use 3.3V-compatible SPI logic and verify the exact reader's power requirements and wiring before connecting it.

## Build

The project uses the official StickS3 PlatformIO target configuration (ESP32-S3, 8 MB flash, QIO/OPI memory) with M5Unified 0.2.12 or newer.

Install PlatformIO and run:

```bash
pio run -e sticks3
```

The application binary is generated at:

```
.pio/build/sticks3/firmware.bin
```

GitHub Actions builds the firmware on every push to `main` and stores the binary and package as workflow artifacts.

## First start

1. Flash the application binary to the StickS3 using your preferred ESP32-S3 flashing tool.
2. The StickS3 display shows the Wi-Fi network name and generated password.
3. Connect the phone to that Wi-Fi network.
4. Open `http://192.168.4.1` in the phone browser.
5. Select microSD or internal memory and transfer files. If the internal-memory card reports that its filesystem is not ready, tap that card and confirm one-time initialization; this formats only the internal LittleFS partition.

The password is generated once and saved in NVS, so it remains the same after a restart. Hold the device's normal power control to power it on/off; button A retries microSD initialization and button B restarts the firmware.

## Safety and limitations

- The firmware never formats LittleFS automatically. If it cannot mount, it reports internal storage as unavailable rather than erasing data.
- Upload does not overwrite existing files. Rename or remove the destination first.
- ZIP export uses standard ZIP32 with stored entries (no compression); selected folders are traversed recursively. Large folders are browsed in 100-entry pages. Copy/move between storage volumes supports nested folders.
- During transfers, keep the device powered and do not remove the microSD card.
- The firmware build can be validated by CI, but actual SD module wiring and behavior must still be checked on the physical hardware with non-important test files first.

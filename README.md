# StickS3 File Hub

Wi-Fi file manager for **M5Stack StickS3**. The device starts a password-protected Wi-Fi access point. Connect a phone to **StickS3-FileManager**, then open **http://192.168.4.1**.

## Features

- Separate **microSD** and **internal LittleFS** storage.
- Upload files from a phone, download files to the phone and preview supported text, image, audio, video and PDF files in the phone browser.
- Export selected files/folders or the entire selected storage as one standard ZIP32 archive. Folder contents are included recursively. The device reads each file once, calculates CRC32 while streaming it, and writes ZIP data descriptors; the browser's native download manager saves the stream without holding a second full-size Blob in memory.
- Create folders, rename, delete recursively and select multiple items.
- Copy or move files and folders between microSD and internal flash with per-item results and destination-size verification.
- Storage meters, file/folder counters, file-type badges, list/card layouts, sorting and file/folder filters.
- Search across the entire selected storage, recursively through all nested folders, including case-insensitive Cyrillic filename/path matching. Results include the exact path so files with identical names remain distinguishable. With an empty search, the current folder shows every real direct child; the response is streamed in small chunks.
- Multi-file upload queue with progress and a final success/error report.
- Responsive mobile interface, clickable breadcrumbs and bulk actions.
- Device status screen with Wi-Fi name/password, IP address and storage state.
- Wi-Fi password saved in NVS and preserved across application restarts.
- No automatic LittleFS formatting on mount failure.

## M5Launcher backup files

Files ending in `.bak` are not created by this File Hub firmware. The M5Launcher changelog says that M5Launcher stopped creating these backups starting in version 1.2.0. Update M5Launcher itself to version 1.2.0 or later to prevent new launcher-created `.bak` files. Existing backup files are left untouched by File Hub; inspect them before deleting. If the extension is actually `.bmk` rather than `.bak`, this note may not apply.

## Hardware

StickS3 does **not** have a built-in microSD slot. microSD support requires an external SPI reader connected through the expansion bus. Default GPIO mapping and electrical notes are in [docs/HARDWARE.md](docs/HARDWARE.md). Use 3.3V-compatible SPI logic and verify the exact reader's wiring and power requirements before connecting it.

## Install / first start

This repository's release artifact `StickS3-FileHub.bin` is an **application binary for M5Launcher**, not a complete ESP32 factory flash image.

1. Download `StickS3-FileHub.bin` from the successful GitHub Actions build artifact.
2. Transfer the BIN to a location that M5Launcher can access.
3. In **M5Launcher**, select the BIN and launch/install it as an application. Do not use a full-firmware flash operation and do not write this application BIN to address `0x0`.
4. The StickS3 display shows the Wi-Fi network name and password.
5. Connect the phone to that Wi-Fi network. If Android reports that the network has no internet access, choose to stay connected; this is a local connection to the device.
6. On some Android versions, a **Войти в сеть** / captive-portal notification may appear; opening it should redirect to the local file manager. If it does not appear, open `http://192.168.4.1` manually.
7. Select **Внутренняя память** or **microSD**, then upload, download, preview or manage files.

The password is generated once and saved in NVS, so it remains the same after a restart or application update that preserves NVS. Button A retries microSD initialization; button B restarts the firmware.

### First use of internal memory

If the internal-memory card reports that its filesystem is not ready, tap the card and confirm one-time initialization. This formats **only the LittleFS data partition**. Do not confirm unless you are comfortable erasing files already stored in that partition. A normal mount failure does not trigger an automatic format.

### microSD setup

1. Power off the StickS3 before connecting or removing the external SPI reader/card.
2. Wire the reader according to [docs/HARDWARE.md](docs/HARDWARE.md).
3. Power on the device and check the microSD status.
4. If the card is not detected, check the module's voltage requirements, ground, GPIO wiring and card formatting. Press button A to retry mounting.

## Android captive-portal behavior

The access point provides a wildcard DNS response to `192.168.4.1` and redirects unknown HTTP requests to the file manager. This is a best-effort implementation of the legacy captive-portal detection flow. Android decides independently whether to display **Войти в сеть**; the notification is not guaranteed on every Android version or device. The newer Captive Portal API uses DHCP option 114 and a valid HTTPS API endpoint; the ESP32 Arduino SoftAP configuration used here does not advertise that option. Manual access through `http://192.168.4.1` always remains available while connected to the device Wi-Fi.

## Copy complete folders to a phone (without ZIP)

The app exposes a **read-only WebDAV** network folder on port **8080**:

`http://192.168.4.1:8080/`

Connect to the StickS3 Wi-Fi, then add this address in a phone file manager that supports WebDAV. The server exposes the mounted storage roots as `microSD` and `Внутренняя память`. Open the required folder and copy it to the phone's local storage. Nested folders and real filenames are served directly; no ZIP archive is created. WebDAV is read-only, so the phone cannot change or delete files on the StickS3 through this connection. The standard browser is not a WebDAV file manager; use a compatible file manager app. If the device does not have an external microSD module mounted, only internal memory will appear.

## ZIP export

1. Open the storage that contains the files.
2. Select the required files and/or folders using their checkboxes.
3. Press **ZIP выбранного** to archive the checked items, or **ZIP всей памяти** to include every file and folder in the selected storage.
4. The browser downloads `StickS3-files.zip` directly to its Downloads folder. The transfer is streamed; it does not first build a second full-size Blob in browser memory.

Limits: up to 512 individually selected top-level items, 10,000 total ZIP entries and ZIP32's 4 GB archive limit. ZIP uses stored entries without compression, so the result is approximately the same size as its contents. File data is read once; CRC32 is calculated while each file is streamed. Keep the device powered and connected to its Wi-Fi network until the browser confirms the download is complete.

## Build from source

The project uses PlatformIO with the ESP32-S3 StickS3 target and M5Unified.

```bash
python -m pip install --upgrade platformio
pio run -e sticks3
```

The application binary is generated at `.pio/build/sticks3/firmware.bin`. GitHub Actions compiles the firmware, checks the embedded browser JavaScript syntax, and publishes the BIN and complete package as workflow artifacts for 30 days.

## Safety and limitations

- LittleFS is never formatted automatically. A mount failure is reported rather than silently erasing data.
- Upload does not overwrite existing files; rename or delete the destination first.
- ZIP is standard ZIP32 with no compression. ZIP64 is not supported; this build allows up to 10,000 archive entries and ZIP32's 4 GB size limit.
- ZIP assembly and copy/move operations run synchronously on the device. Avoid removing the card, restarting the device or disconnecting Wi-Fi during an operation.
- Recursive search can take time on very large directory trees. Results are streamed to the browser and are not paginated.
- ZIP is transferred using the browser's native download manager rather than a JavaScript Blob, reducing peak phone memory use. Physical download behavior still needs validation on the target phone.
- CI verifies JavaScript syntax and compiles the firmware. Physical operation, external SD wiring and browser-specific download behavior still require a test on the actual StickS3 and phone.

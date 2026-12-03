# StickS3 File Manager

Wi-Fi file manager firmware for M5Stack StickS3. It creates a password-protected Wi-Fi access point; connect a phone and open http://192.168.4.1.

Features: responsive mobile web interface, microSD listing, phone-to-SD upload, SD-to-phone download, folder creation, rename, delete files and empty folders, multi-select delete, storage statistics and upload progress.

## Hardware
StickS3 has no built-in microSD slot. An external SPI microSD reader is required. Default Hat2 GPIO mapping: SCK=5, MISO=4, MOSI=6, CS=7. Connect GND and suitable power. Use 3.3V-compatible logic. Verify your exact module and wiring before powering it.

## Build
Install PlatformIO and run pio run -e sticks3. Output: .pio/build/sticks3/firmware.bin.

On first boot, the screen displays the generated Wi-Fi password. Connect your phone to StickS3-FileManager and visit http://192.168.4.1.

## Limitations
Folder deletion is limited to empty folders. File transfers are streamed. Do not remove the SD card or power off during writes. This is an initial test build; test with non-important files first.

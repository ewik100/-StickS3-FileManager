# StickS3 hardware notes

## microSD

M5Stack StickS3 has no onboard microSD socket. This firmware expects an external SPI microSD reader connected through the Hat2 expansion bus.

| Signal | GPIO |
|---|---:|
| SCK | G5 |
| MISO | G4 |
| MOSI | G6 |
| CS | G7 |

The pins above match the default values at the top of `src/main.cpp`. Connect ground and a supply suitable for the exact reader module. Use 3.3V-compatible logic on every SPI signal. Some microSD breakout boards contain level shifters and regulators; others do not. Verify the module schematic and voltage requirements before powering it. Do not hot-plug the card or module while the StickS3 is powered.

## Display and buttons

The StickS3 display is 1.14-inch ST7789P3, 135 × 240 pixels. The firmware rotates it to landscape for a 240 × 135 status screen. KEY1 is handled as button A (retry SD initialization); KEY2 is handled as button B (restart).

## Storage behavior

- microSD is mounted through the external SPI bus.
- Internal flash is mounted as LittleFS.
- LittleFS is mounted with auto-format disabled. A mount failure never triggers an automatic format.
- The Wi-Fi password is stored in NVS and survives application restarts.

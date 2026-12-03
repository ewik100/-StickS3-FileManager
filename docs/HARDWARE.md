# StickS3 microSD wiring

There is no onboard microSD socket on M5Stack StickS3. This firmware expects an external SPI microSD reader connected through Hat2.

| Signal | GPIO |
|---|---:|
| SCK | 5 |
| MISO | 4 |
| MOSI | 6 |
| CS | 7 |

Also connect GND and a correctly rated supply. Use a 3.3V-compatible logic interface. These defaults are configurable at the top of src/main.cpp. Confirm the exact breakout board pin labels and electrical requirements before connecting. Do not hot-plug while powered.

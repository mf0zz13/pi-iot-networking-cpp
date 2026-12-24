# Hardware facts and where they come from

| Fact | Used in | Source |
|---|---|---|
| GPIO is 3.3 V logic and not 5 V tolerant | 03, 05 | https://www.raspberrypi.com/documentation/hardware/ |
| 50 mA across all GPIO pins; 16 mA per pin is the general figure (older chips) | 03 | https://www.raspberrypi.com/documentation/hardware/raspberrypi/usb/ |
| Pi 4 (BCM2711) pads: 1-8 mA drive strength, default 4 mA; this is not a current limiter | 03 | same page |
| SDA has an on-board 1.8 kΩ pull-up to 3.3 V | 05 | https://www.raspberrypi.com/documentation/hardware/raspberrypi/usb/ |
| Raspberry Pi OS is based on Debian Trixie; 64-bit build supports Pi 4 | 01 | https://www.raspberrypi.com/documentation/usage/i2c/ |

Checked 2026-12-23.

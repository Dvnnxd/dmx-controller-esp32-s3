# ESP32-S3 N16R8 / PCB R2

The default firmware target is now `esp32s3_n16r8`, using the local board manifest
`boards/esp32s3_pcb_n16r8.json`: ESP32-S3, 16 MB Quad-SPI flash, 8 MB Octal PSRAM
(`qio_opi`, `BOARD_HAS_PSRAM`). Platform and library versions remain pinned.

The latest user wiring table supersedes the earlier DMX1-to-GPIO40 revision:
DMX1 uses TX38/DE39, DMX2 uses TX40/DE42, and OLED uses SDA1/SCL2.
GPIO35–37 remain unused because they belong to the N16R8 module's Octal PSRAM.

## Active wiring

All numbers below are **GPIO numbers**, not connector positions. The source of
truth is `pcb_pinout.h`, transcribed from the user's R2 PCB pinout with the
latest wiring table.

| Function | GPIO |
| --- | --- |
| DMX1 DI / TX | 38 |
| DMX1 DE + /RE | 39 |
| DMX2 DI / TX | 40 |
| DMX2 DE + /RE | 42 |
| W5500 MOSI / MISO / SCK / CS | 11 / 13 / 12 / 10 |
| W5500 reset | 14, active LOW |
| W5500 interrupt | 9, reserved; Ethernet library uses polling |
| microSD MOSI / MISO / SCK / CS | 17 / 16 / 18 / 15 |

SD signal directions follow the physical PCB connections. The old net names
MISO_SD and MOSI_SD are reversed relative to the actual signals and are not used
as the code mapping. W5500 uses global Arduino SPI (FSPI / SPI2 on S3), while SD
uses a separate SPIClass(HSPI), SPI3 on S3. The existing conservative 200 kHz SD
clock is retained. W5500 now receives a hardware reset pulse on GPIO14 at startup.

The two DMX outputs retain UART1 and UART2, independent universes 0 and 1,
250 kbaud 8N2 and 30 ms frame interval. RX/RO is not connected. DE+/RE goes LOW
before driver initialization and HIGH only after both outputs initialize.
The pinned esp_dmx UART2 context fix still applies to the S3's three UARTs.

## Reserved peripherals

| Function | GPIO |
| --- | --- |
| OLED SDA / SCL | 1 / 2 |
| SIG1 / SIG2 / SIG3 / SIG4 | 7 / 6 / 5 / 4 |
| NEO | 8 |

These are documented constants; the project does not yet implement OLED, NEO or
SIG drivers. No new writes are made to these pins. The firmware does not use an
onboard RGB LED driver, including the DevKitC-1 v1.1 RGB LED attached to GPIO38.
74HCT245 /OE and DIR are hardwired per the PCB; no GPIO is allocated to them.

The optional address-line transistor is still disabled. Its GPIO whitelist now
allows only otherwise unassigned S3 pins 21 or 47 and requires separate wiring.
The experimental SM18522 RMT address writer also remains disabled, as before.
Its classic ESP32 eight-block RMT transport is not validated for S3; enabling it
on S3 deliberately produces a clear compile-time error instead of using an
incompatible RMT configuration. Normal DMX, Art-Net and custom fixture scenes
are unaffected.

## Build and upload

```
pio run -e esp32s3_n16r8
pio run -e esp32s3_n16r8 -t upload --upload-port COMx
pio device monitor --port COMx --baud 115200
```

Use the board's **native ESP32-S3 USB connector** for the Serial console: USB
Serial/JTAG mode with CDC on boot is enabled. GPIO19/20 remain available for
native USB, and UART0 GPIO43/44 is not used for the console. Flashing via an
onboard USB-to-UART bridge is also possible, but application Serial logging is
on native USB with this configuration. Startup waits at most 1.5 seconds for
Serial; DMX can start without a connected monitor.

The output is `.pio/build/esp32s3_n16r8/firmware.bin`. Let PlatformIO handle
bootloader and partition offsets when uploading; this application binary alone
is not a merged full-flash image. Do not use an old `esp32_w5500` binary from a
previous build directory on the S3.

Flash is configured for 16 MB, but `partitions.csv` deliberately retains the
existing 20 KiB NVS, 3 MiB application and 960 KiB LittleFS layout and offsets.
The remaining 12 MiB is reserved. This avoids an unrelated storage migration or
filesystem resize. No erase or automatic format has been introduced. Existing
microSD scene paths and record formats are unchanged.

Startup logs print board identity, flash/PSRAM sizes, both DMX pin pairs and both
SPI mappings. On hardware, verify flash reports 16777216 and PSRAM reports
8388608 bytes, W5500 detection succeeds, and scene storage reports microSD.
Electrical behavior and PSRAM availability still require testing on the PCB.

## Verification

Build: PlatformIO compiles an ESP32-S3 image with a 16 MB flash header, using the
SDK's QIO flash / Octal PSRAM configuration. Host regressions exercise actual
DMX initialization routing (TX38/TX40, DE39/DE42), reset14 LOW/HIGH, SPI pin
mapping, microSD CS15, and no GPIO35–37 writes, in addition to existing Art-Net,
scene, custom channel, storage/legacy migration, diagnostics and node tests.

No firmware was uploaded and no physical PCB test was performed during this port.

References: [Espressif memory configuration](https://docs.espressif.com/projects/arduino-esp32/en/latest/troubleshooting.html)
and [ESP32-S3 DevKitC-1 hardware](https://documentation.espressif.com/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/user_guide_v1.1.html).

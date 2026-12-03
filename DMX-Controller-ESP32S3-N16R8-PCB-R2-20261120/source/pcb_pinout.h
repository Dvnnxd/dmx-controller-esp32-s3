#pragma once
#if defined(DMX_PCB_ESP32S3_N16R8)
#include <sdkconfig.h>
#endif
// PCB R2, ESP32-S3-WROOM-1 N16R8. GPIO numbers, NOT J3/J4 pin numbers.
// Latest user wiring table supersedes the earlier DMX1-to-GPIO40 mapping.
namespace PcbPins {
constexpr int DMX1_TX = 38, DMX1_ENABLE = 39;
constexpr int DMX2_TX = 40, DMX2_ENABLE = 42;
constexpr int LAN_MOSI = 11, LAN_MISO = 13, LAN_SCK = 12, LAN_CS = 10;
constexpr int LAN_RESET = 14, LAN_INTERRUPT = 9;
// PCB net names MOSI_SD / MISO_SD are reversed; use physical signal direction.
constexpr int SD_MOSI = 17, SD_MISO = 16, SD_SCK = 18, SD_CS = 15;
// Reserved peripherals: no OLED/LED/SIG driver is initialized by this firmware.
constexpr int OLED_SDA = 1, OLED_SCL = 2, NEO = 8;
constexpr int SIG1 = 7, SIG2 = 6, SIG3 = 5, SIG4 = 4;
}
#if defined(DMX_PCB_ESP32S3_N16R8) && !CONFIG_IDF_TARGET_ESP32S3
#error "PCB R2 requires an ESP32-S3 build target"
#endif

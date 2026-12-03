#pragma once
#include <cstdint>
#include "pcb_pinout.h"
// On ESP32-S3 Arduino, global SPI uses FSPI (SPI2); SD uses HSPI (SPI3).
// Keep physically separate buses: the SD adapter must not share W5500 MISO.
constexpr int SHARED_SPI_SCK = PcbPins::LAN_SCK;
constexpr int SHARED_SPI_MISO = PcbPins::LAN_MISO;
constexpr int SHARED_SPI_MOSI = PcbPins::LAN_MOSI;
constexpr int W5500_CS = PcbPins::LAN_CS;
constexpr int SCENE_SD_SCK = PcbPins::SD_SCK;
constexpr int SCENE_SD_MISO = PcbPins::SD_MISO;
constexpr int SCENE_SD_MOSI = PcbPins::SD_MOSI;
constexpr int SCENE_SD_CS = PcbPins::SD_CS;
// Long jumper wires and common 6-pin adapters can corrupt read-back at 400 kHz.
// Scene files are small, so reliability is more useful than transfer speed.
constexpr uint32_t SCENE_SD_FREQUENCY = 200000;

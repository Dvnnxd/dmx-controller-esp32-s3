#pragma once

#include <stdint.h>
#include "shared_spi_pins.h"

// PCB R2: dedicated W5500 reset on GPIO14; INT9 is unused by polling Ethernet.
struct LanConfig {
  bool confirmed = true;
  int sck = SHARED_SPI_SCK;
  int miso = SHARED_SPI_MISO;
  int mosi = SHARED_SPI_MOSI;
  int cs = W5500_CS;
  int reset = PcbPins::LAN_RESET;
  uint8_t ip[4] = {192, 168, 88, 160};
  uint8_t gateway[4] = {192, 168, 88, 88}; // observed router of the connected PC
  uint8_t mask[4] = {255, 255, 255, 0};
  uint16_t universe = 0; // Art-Net Port-Address: Net 0, Sub-Net 0, Universe 0
  uint32_t lossTimeoutMs = 3000; // blackout after no accepted ArtDmx
};

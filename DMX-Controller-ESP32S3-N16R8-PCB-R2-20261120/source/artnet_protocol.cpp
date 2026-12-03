#include "artnet_protocol.h"
#include <string.h>

namespace ArtNetProtocol {
namespace {
constexpr uint8_t ID[8] = {'A', 'r', 't', '-', 'N', 'e', 't', 0};
uint16_t bigEndian(const uint8_t *p) {
  return (static_cast<uint16_t>(p[0]) << 8) | p[1];
}
}

Packet parse(const uint8_t *data, size_t size) {
  Packet result;
  if (!data || size < 12 || memcmp(data, ID, sizeof(ID)) != 0) return result;
  if (bigEndian(data + 10) < 14) return result;
  uint16_t opcode = data[8] | (static_cast<uint16_t>(data[9]) << 8);
  if (opcode == 0x2000) {
    if (size >= 14) result.kind = Kind::Poll;
    return result;
  }
  if (opcode != 0x5000) {
    result.kind = Kind::Unsupported;
    return result;
  }
  if (size < 18 || (data[15] & 0x80)) return result;
  const uint16_t length = bigEndian(data + 16);
  if (length < 2 || length > 512 || (length & 1) || size < 18u + length)
    return result;
  result.kind = Kind::Dmx;
  result.universe = data[14] | (static_cast<uint16_t>(data[15]) << 8);
  result.length = length;
  result.sequence = data[12];
  result.channels = data + 18;
  return result;
}

void makePollReply(uint8_t (&reply)[POLL_REPLY_SIZE], const uint8_t ip[4],
                   const uint8_t mac[6], uint16_t universe, bool dhcp,
                   bool transmitting) {
  memset(reply, 0, sizeof(reply));
  memcpy(reply, ID, sizeof(ID));
  reply[9] = 0x21; // OpPollReply, little endian
  memcpy(reply + 10, ip, 4);
  reply[14] = PORT & 0xff;
  reply[15] = PORT >> 8;
  reply[17] = 1; // firmware version 0.1
  reply[18] = (universe >> 8) & 0x7f;
  reply[19] = (universe >> 4) & 0x0f;
  reply[21] = 0xff; // OemUnknown: private prototype, no assigned OEM code
  reply[23] = 0x20; // address configured in software
  const char shortName[] = "ESP32-DMX";
  const char longName[] = "ESP32 W5500 SM18522PH Art-Net to DMX512";
  const char report[] = "#0001 [0001] Ready";
  memcpy(reply + 26, shortName, sizeof(shortName));
  memcpy(reply + 44, longName, sizeof(longName));
  memcpy(reply + 108, report, sizeof(report));
  reply[173] = 2; // two physical outputs, consecutive universes
  reply[174] = 0x80; // DMX512 output only; no physical input
  reply[182] = transmitting ? 0x80 : 0;
  reply[190] = universe & 0x0f;
  reply[175] = reply[174];
  reply[183] = reply[182];
  reply[191] = (universe + 1) & 0x0f;
  memcpy(reply + 201, mac, 6);
  memcpy(reply + 207, ip, 4);
  reply[211] = 1; // root device bind index
  reply[212] = 0x04 | (dhcp ? 0x02 : 0); // DHCP capable; no sACN claim
}
} // namespace ArtNetProtocol

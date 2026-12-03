#pragma once

#include <stddef.h>
#include <stdint.h>

// Four-output Art-Net receiver codec, independent of Ethernet hardware.
// Art-Net is a trademark of Artistic Licence. Protocol: https://art-net.org.uk
namespace ArtNetProtocol {
constexpr uint16_t PORT = 6454;
constexpr size_t MAX_DMX_PACKET = 530;
constexpr size_t POLL_REPLY_SIZE = 239;

enum class Kind { Invalid, Poll, Dmx, Unsupported };
struct Packet {
  Kind kind = Kind::Invalid;
  uint16_t universe = 0;
  uint16_t length = 0;
  uint8_t sequence = 0;
  const uint8_t *channels = nullptr; // payload starts at CH1, no DMX start code
};

Packet parse(const uint8_t *data, size_t size);
void makePollReply(uint8_t (&reply)[POLL_REPLY_SIZE], const uint8_t ip[4],
                   const uint8_t mac[6], uint16_t universe, bool dhcp,
                   bool transmitting);
} // namespace ArtNetProtocol

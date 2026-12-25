#pragma once
#include "pulseroute/pulse.hpp"
#include <array>
#include <map>

namespace bench {
using namespace pulse;
struct Profile {
  unsigned kbps, delay_us, jitter_us, loss_ppm;
};
struct Datagram {
  Packet packet;
  unsigned attempt;
};

// Either a virtual duplex link, or two connected, inherited UDP sockets.
class Link {
  std::vector<Profile> profiles_;
  unsigned seed_;
  Clock::duration duration_;
  std::array<Time, 2> free_{};
  std::array<std::multimap<Time, Datagram>, 2> arrivals_;
  std::array<int, 2> sockets_;
  Time origin_;
  bool simulated() const { return !profiles_.empty(); }

public:
  size_t drops = 0;
  Link(std::vector<Profile> profiles, unsigned seed, Clock::duration duration,
       int tx, int rx);
  Time now{};
  void send(const Packet &packet, unsigned attempt);
  std::optional<Datagram> receive(bool ack);
  void advance(Time wake, Link *other = nullptr);
};
} // namespace bench

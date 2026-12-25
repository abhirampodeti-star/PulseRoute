#pragma once
#include "reliability.hpp"
#include <array>
#include <set>

namespace pulse {
enum class Routing { primary, secondary, adaptive, redundant };
enum class Reason { original, retry, replica, probe };
struct Transmission {
  size_t path;
  Packet packet;
  Reason reason;
  unsigned attempt;
};
struct Route {
  Window window{0, 200ms};
  Time probe_due{};
  uint32_t probe = 0;
  unsigned misses = 0, failures = 0, recoveries = 0;
  bool up = true;
};
struct RouteStats {
  unsigned confirmed = 0, expired = 0, exhausted = 0, rerouted = 0,
           replicas = 0;
};
constexpr uint32_t probe_bit = 1u << 31;

// One bounded session. Application IDs must be unique and below probe_bit.
class Multipath {
  struct Delivery {
    Message message;
    std::array<unsigned, 2> attempts{};
    size_t last = 0;
    unsigned retries = 0;
  };
  Routing mode_;
  Queue queue_{128};
  std::array<Route, 2> routes_;
  std::map<uint32_t, Delivery> pending_;
  RouteStats stats_;
  bool enabled(size_t i) const;
  Budget budget(size_t i) const;
  void update(Time now);
  void start_probe(size_t i, Time now, std::vector<Transmission> &out);
  std::array<uint32_t, 2> sequence_{};
  std::array<Time, 2> deferred_{};

public:
  explicit Multipath(Routing mode) : mode_(mode) {}
  Admission submit(const Message &message, Time now);
  std::vector<Transmission> poll(Time now);
  void acknowledge(size_t path, const Packet &ack, Time now);
  Time wake(Time now);
  const Route &route(size_t i) const { return routes_.at(i); }
  const RouteStats &stats() const { return stats_; }
  const Queue &queue() const { return queue_; }
};

// Both sockets must belong to the same session. Acknowledge every reliable
// copy on its own path, even if the application has already seen the ID.
class PathReceiver {
  std::set<uint32_t> seen_;

public:
  struct Result {
    bool deliver;
    std::optional<Packet> ack;
  };
  Result accept(const Packet &p);
};
} // namespace pulse

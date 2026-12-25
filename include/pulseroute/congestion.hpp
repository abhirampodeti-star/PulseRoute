#pragma once
#include "monitor.hpp"
namespace pulse {

// One controller per peer. Units include the PulseRoute header, not IP/UDP.
class Congestion {
public:
  static constexpr size_t mtu = 1200;
  struct Flight {
    size_t bytes;
    uint64_t serial;
    uint64_t delivered_at_send;
    Time sent;
  };

private:
  size_t cwnd_ = 4 * mtu, flight_ = 0, peak_ = 0, credit_ = 0;
  uint64_t serial_ = 0, recovery_ = 0, reductions_ = 0, delivered_ = 0;
  double rate_ = 0;
  Time ready_ = Time::min();

public:
  size_t cwnd() const { return cwnd_; }
  size_t inflight() const { return flight_; }
  size_t peak() const { return peak_; }
  size_t available() const { return cwnd_ - std::min(cwnd_, flight_); }
  uint64_t reductions() const { return reductions_; }
  double delivery_bps() const { return rate_; }
  Time ready() const { return ready_; }
  uint32_t pacing_bps(const NetworkMonitor &net) const;
  Flight charge(size_t bytes, Time now, const NetworkMonitor &net);
  void release(const Flight &f);
  void confirm(const Flight &f, Time now, bool clean);
  void timeout(const Flight &f);
};
} // namespace pulse

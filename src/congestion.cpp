#include "pulseroute/congestion.hpp"
namespace pulse {
uint32_t Congestion::pacing_bps(const NetworkMonitor &net) const {
  const double rtt_ms = net.samples() ? std::max(1.0, net.srtt_ms()) : 100.0;
  const double window_rate = cwnd_ * 8000.0 / rtt_ms;
  // Permit probing even when tiny, application-limited samples dominate.
  const double probe = std::max(1.25 * rate_, mtu * 8000.0 / rtt_ms);
  return static_cast<uint32_t>(
      std::clamp(rate_ ? std::min(window_rate, probe) : window_rate, 1.0, 1e9));
}
Congestion::Flight Congestion::charge(size_t bytes, Time now,
                                      const NetworkMonitor &net) {
  if (!bytes || bytes > mtu || bytes > available())
    throw std::logic_error("invalid congestion charge");
  flight_ += bytes;
  peak_ = std::max(peak_, flight_);
  auto spacing = std::chrono::duration<double>(8.0 * bytes / pacing_bps(net));
  ready_ = now + std::chrono::ceil<Clock::duration>(spacing);
  return {bytes, ++serial_, delivered_, now};
}
void Congestion::release(const Flight &f) {
  if (f.bytes > flight_)
    throw std::logic_error("flight accounting underflow");
  flight_ -= f.bytes;
}
void Congestion::confirm(const Flight &f, Time now, bool clean) {
  release(f);
  delivered_ += f.bytes;
  if (clean && now > f.sent) {
    // Sample all bytes acknowledged during this packet's flight.
    double sample = (delivered_ - f.delivered_at_send) * 8.0 /
                    std::chrono::duration<double>(now - f.sent).count();
    rate_ = rate_ ? 0.875 * rate_ + 0.125 * sample : sample;
  }
  if (f.serial <= recovery_)
    return;
  credit_ += f.bytes;
  if (credit_ >= cwnd_) {
    credit_ -= cwnd_;
    cwnd_ = std::min(cwnd_ + mtu, 256 * mtu);
  }
}
void Congestion::timeout(const Flight &f) {
  release(f);
  // All attempts already in flight at the first timeout share a loss epoch.
  if (f.serial <= recovery_)
    return;
  recovery_ = serial_;
  credit_ = 0;
  cwnd_ = std::max(mtu, cwnd_ / 2);
  ++reductions_;
}
} // namespace pulse

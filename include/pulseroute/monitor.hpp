#pragma once
#include "pulse.hpp"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace pulse {
// One estimator per peer. Preserve fractional milliseconds until arming timers.
class NetworkMonitor {
  using Ms = std::chrono::milliseconds;
  Ms rto_;
  double last_ = 0, srtt_ = 0, variation_ = 0, jitter_ = 0;
  uint64_t samples_ = 0, timeouts_ = 0, confirmed_ = 0;

public:
  static constexpr Ms max_rto{5000};
  explicit NetworkMonitor(Ms initial) : rto_(initial) {
    if (initial <= 0ms || initial > max_rto)
      throw std::invalid_argument("initial RTO outside (0,5000] ms");
  }

  void on_ack(Clock::duration elapsed, bool retransmitted) {
    if (elapsed < Clock::duration::zero())
      throw std::invalid_argument("negative RTT");
    ++confirmed_;
    if (retransmitted)
      return; // Karn: cannot identify which attempt produced the ACK.
    const auto sample =
        std::chrono::duration<double, std::milli>(elapsed).count();
    if (samples_)
      jitter_ += (std::abs(sample - last_) - jitter_) / 16;
    last_ = sample;
    if (!samples_) {
      srtt_ = last_;
      variation_ = last_ / 2;
    } else {
      variation_ = 0.75 * variation_ + 0.25 * std::abs(srtt_ - last_);
      srtt_ += (last_ - srtt_) / 8;
    }
    ++samples_;
    const double estimate = srtt_ + std::max(1.0, 4 * variation_);
    rto_ =
        Ms{static_cast<Ms::rep>(std::ceil(std::clamp(estimate, 50.0, 5000.0)))};
  }
  void on_timeout() { ++timeouts_; }
  Ms rto() const { return rto_; }
  uint64_t samples() const { return samples_; }
  uint64_t timeouts() const { return timeouts_; }
  double last_ms() const { return last_; }
  double srtt_ms() const { return srtt_; }
  double jitter_ms() const { return jitter_; }
  double variation_ms() const { return variation_; }
  double timeout_ratio() const {
    const auto outcomes = timeouts_ + confirmed_;
    return outcomes ? double(timeouts_) / outcomes : 0.0;
  }
};
} // namespace pulse

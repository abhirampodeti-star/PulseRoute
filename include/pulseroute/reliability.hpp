#pragma once
#include "pulse.hpp"
#include <algorithm>
#include <map>
#include <stdexcept>
namespace pulse {
// One window per destination. IDs must be unique for the session.
class Window {
  struct Pending {
    Message message;
    Time due;
    unsigned retries;
  };
  std::map<uint32_t, Pending> pending_;
  unsigned limit_;
  std::chrono::milliseconds rto_;

public:
  unsigned acked = 0, retried = 0, expired = 0, exhausted = 0;
  Window(unsigned limit, std::chrono::milliseconds rto)
      : limit_(limit), rto_(rto) {
    if (rto <= 0ms)
      throw std::invalid_argument("nonpositive timeout");
  }
  void track(const Message &m, Time now) {
    if (m.packet.kind != Kind::reliable)
      return;
    if (pending_.size() >= 256 ||
        !pending_.emplace(m.packet.id, Pending{m, now + rto_, 0}).second)
      throw std::logic_error("window full or ID reused");
  }
  bool empty() const { return pending_.empty(); }
  Time next() const {
    Time result = Time::max();
    for (auto &[id, p] : pending_)
      result = std::min({result, p.due, p.message.deadline});
    return result;
  }
  void acknowledge(const Packet &packet, Time now) {
    if (packet.kind != Kind::ack)
      return;
    auto i = pending_.find(packet.id);
    if (i == pending_.end())
      return;
    if (now >= i->second.message.deadline)
      ++expired;
    else
      ++acked;
    pending_.erase(i);
  }
  // Leave a full timeout after the final retry for its ACK.
  template <class Send> void service(Time now, Send send) {
    for (auto i = pending_.begin(); i != pending_.end();) {
      auto &p = i->second;
      if (now >= p.message.deadline)
        ++expired;
      else if (now < p.due) {
        ++i;
        continue;
      } else if (p.retries >= limit_)
        ++exhausted;
      else {
        send(p.message.packet);
        ++retried;
        ++p.retries;
        p.due = now + rto_;
        ++i;
        continue;
      }
      i = pending_.erase(i);
    }
  }
};
} // namespace pulse

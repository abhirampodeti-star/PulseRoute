#pragma once
#include "congestion.hpp"
#include <map>
namespace pulse {
// One window per destination. IDs must be unique for the session.
class Window {
  struct Pending {
    Message message;
    Time due;
    std::chrono::milliseconds timeout;
    std::optional<Congestion::Flight> flight;
    unsigned retries;
    bool probe;
  };
  std::map<uint32_t, Pending> pending_;
  std::multimap<Time, Congestion::Flight> unconfirmed_;
  unsigned limit_;
  NetworkMonitor monitor_;
  Congestion control_;

  void update(Time now);
  Pending *retry();

public:
  unsigned acked = 0, retried = 0, expired = 0, exhausted = 0;
  Window(unsigned limit, std::chrono::milliseconds rto)
      : limit_(limit), monitor_(rto) {}
  const NetworkMonitor &monitor() const { return monitor_; }
  const Congestion &control() const { return control_; }
  Budget budget() const;
  void track(const Message &m, Time now, unsigned prior_attempts = 0,
             std::chrono::milliseconds override_rto = 0ms, bool probe = false);
  bool outstanding(uint32_t id) const { return pending_.contains(id); }
  void cancel(uint32_t id);
  void advance(Time now) { update(now); }
  bool empty() const { return pending_.empty(); }
  Time next() const;
  void acknowledge(const Packet &packet, Time now);

  // At most one retry per pacing opportunity. Retain unsent retries for
  // late ACKs, deadline expiry, or the next available window credit.
  template <class Send> void service(Time now, Send send) {
    update(now);
    if (now < control_.ready())
      return;
    if (auto p = retry()) {
      send(p->message.packet);
      p->flight =
          control_.charge(p->message.packet.data.size() + 12, now, monitor_);
      ++retried;
      ++p->retries;
      p->timeout = std::min(NetworkMonitor::max_rto, 2 * p->timeout);
      p->due = now + p->timeout;
    }
  }

  // Run service before dispatch. The application interval gates only new data.
  template <class Send>
  bool dispatch(Queue &q, Time now, Send send,
                Policy policy = Policy::adaptive) {
    q.expire(now);
    if (now < control_.ready() || retry())
      return false;
    auto m = q.take(policy, now, budget());
    if (!m)
      return false;
    send(m->packet);
    track(*m, now);
    return true;
  }
  Time wake(const Queue &q, Time application_ready);
};
} // namespace pulse

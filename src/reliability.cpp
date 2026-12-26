#include "pulseroute/reliability.hpp"
namespace pulse {
Budget Window::budget() const {
  return {control_.pacing_bps(monitor_),
          control_.available(),
          monitor_.srtt_ms() / 2,
          monitor_.timeout_ratio(),
          double(monitor_.rto().count()),
          pending_.size() < 256,
          limit_ > 0};
}
void Window::cancel(uint32_t id) {
  auto i = pending_.find(id);
  if (i == pending_.end())
    return;
  if (i->second.flight)
    control_.release(*i->second.flight);
  pending_.erase(i);
}
void Window::track(const Message &m, Time now, unsigned prior_attempts,
                   std::chrono::milliseconds override_rto, bool probe) {
  if (m.packet.kind == Kind::ack)
    return;
  if (m.packet.kind == Kind::reliable &&
      (pending_.size() >= 256 || pending_.contains(m.packet.id)))
    throw std::logic_error("window full or ID reused");
  auto flight = control_.charge(m.packet.data.size() + 12, now, monitor_);
  if (m.packet.kind == Kind::data) {
    // No ACK for best effort. Reserve budget for one estimated RTT.
    auto hold = std::chrono::duration<double, std::milli>(
        monitor_.samples() ? std::max(1.0, monitor_.srtt_ms()) : 100.0);
    unconfirmed_.emplace(now + std::chrono::ceil<Clock::duration>(hold),
                         flight);
    return;
  }
  auto rto = override_rto > 0ms ? override_rto : monitor_.rto();
  pending_.emplace(m.packet.id,
                   Pending{m, now + rto, rto, flight, prior_attempts, probe});
}
Time Window::next() const {
  Time result = Time::max();
  for (auto &[id, p] : pending_) {
    result = std::min(result, p.message.deadline);
    if (p.flight)
      result = std::min(result, p.due);
  }
  return result;
}
Window::Pending *Window::retry() {
  Pending *best = nullptr;
  for (auto &[id, p] : pending_) {
    if (p.flight || p.suppressed ||
        p.message.packet.data.size() + 12 > control_.available())
      continue;
    if (!best || p.message.deadline < best->message.deadline)
      best = &p;
  }
  return best;
}
Time Window::wake(const Queue &q, Time application_ready) {
  auto when = std::min(next(), q.earliest_deadline());
  if (!unconfirmed_.empty())
    when = std::min(when, unconfirmed_.begin()->first);
  if (retry())
    when = std::min(when, control_.ready());
  else if (q.fits(budget()))
    when = std::min(when, std::max(application_ready, control_.ready()));
  return when;
}
void Window::acknowledge(const Packet &packet, Time now) {
  if (packet.kind != Kind::ack)
    return;
  auto i = pending_.find(packet.id);
  if (i == pending_.end())
    return;
  auto &p = i->second;
  if (now >= p.message.deadline) {
    if (p.flight)
      control_.release(*p.flight);
    ++expired;
  } else {
    if (p.flight) {
      monitor_.on_ack(now - p.flight->sent, p.retries != 0);
      if (p.probe)
        control_.release(*p.flight);
      else
        control_.confirm(*p.flight, now, p.retries == 0);
    }
    // Late ACKs while a retry is queued complete the message. The original
    // attempt was already counted as timed out and released.
    ++acked;
  }
  pending_.erase(i);
}
void Window::update(Time now) {
  while (!unconfirmed_.empty() && unconfirmed_.begin()->first <= now) {
    control_.release(unconfirmed_.begin()->second);
    unconfirmed_.erase(unconfirmed_.begin());
  }
  for (auto i = pending_.begin(); i != pending_.end();) {
    auto &p = i->second;
    if (now >= p.message.deadline) {
      if (p.flight)
        control_.release(*p.flight);
      ++expired;
    } else if (p.flight && now >= p.due) {
      control_.timeout(*p.flight);
      monitor_.on_timeout();
      p.flight.reset();
      if (p.retries < limit_) {
        ++i;
        continue;
      }
      ++exhausted;
    } else {
      ++i;
      continue;
    }
    i = pending_.erase(i);
  }
}
} // namespace pulse

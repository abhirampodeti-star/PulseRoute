#include "pulseroute/pulse.hpp"
#include <algorithm>
#include <cmath>
#include <set>
namespace pulse {
void Queue::retire_idle_streams() {
  if (service_.empty())
    return;
  std::set<uint32_t> active;
  for (const auto &m : pending_)
    active.insert(m.stream);
  std::erase_if(service_, [&](const auto &entry) {
    return !active.contains(entry.first);
  });
  if (active.empty())
    virtual_time_ = 0;
}
void Queue::expire(Time now) {
  auto removed = std::erase_if(
      pending_, [now](const Message &m) { return m.deadline <= now; });
  stats_.expired += removed;
  if (removed)
    retire_idle_streams();
}
Admission Queue::try_push(const Message &m, Time now) {
  expire(now);
  if (m.packet.data.empty() || m.packet.data.size() > max_payload ||
      (m.packet.kind != Kind::data && m.packet.kind != Kind::reliable) ||
      !m.priority || !std::isfinite(m.utility) || m.utility < 0 ||
      m.deadline <= now) {
    ++stats_.rejected;
    return Admission::invalid;
  }
  bool replaced = false;
  if (m.replacement_key) {
    auto old =
        std::find_if(pending_.begin(), pending_.end(), [&](const auto &item) {
          return item.stream == m.stream &&
                 item.replacement_key == m.replacement_key;
        });
    if (old != pending_.end()) {
      pending_.erase(old);
      ++stats_.replaced;
      replaced = true;
    }
  }
  if (pending_.size() >= capacity_) {
    ++stats_.rejected;
    return Admission::full;
  }
  if (!service_.empty())
    service_.try_emplace(m.stream, virtual_time_);
  pending_.push_back(m);
  pending_.back().queued_at = now;
  return replaced ? Admission::replaced : Admission::accepted;
}
std::optional<Message> Queue::take(Policy policy, Time now, uint32_t rate) {
  return take(policy, now, Budget{rate});
}
Time Queue::earliest_deadline() const {
  Time result = Time::max();
  for (auto &m : pending_)
    result = std::min(result, m.deadline);
  return result;
}
static bool eligible(const Message &m, const Budget &budget) {
  return m.packet.data.size() + 12 <= budget.bytes &&
         (budget.allow_reliable || m.packet.kind != Kind::reliable);
}
bool Queue::fits(const Budget &budget) const {
  return std::any_of(pending_.begin(), pending_.end(),
                     [&](auto &m) { return eligible(m, budget); });
}
const Message *Queue::candidate(Policy policy, Time now,
                                const Budget &budget) const {
  if (!budget.bps)
    throw std::invalid_argument("zero rate");
  if (pending_.empty())
    return {};
  if (policy == Policy::wfq) {
    // Self-clocked fair queueing. Charge wire bytes, including the header.
    std::set<uint32_t> considered;
    const Message *best = nullptr;
    double first = 0;
    for (const auto &m : pending_) {
      if (!eligible(m, budget) || !considered.insert(m.stream).second)
        continue;
      auto it = service_.find(m.stream);
      double start = it == service_.end() ? virtual_time_ : it->second;
      double finish = start + (m.packet.data.size() + 12.0) / m.priority;
      if (!best || finish < first) {
        first = finish;
        best = &m;
      }
    }
    return best;
  }
  // Prefer feasible messages, then reward value per byte and small slack.
  auto score = [&](const Message &m) {
    double bytes = m.packet.data.size() + 12;
    double remaining = std::chrono::duration<double>(m.deadline - now).count();
    double cost = 8 * bytes / budget.bps + budget.delay_ms / 1000;
    if (cost > remaining)
      return -cost;
    // Credit one extra opportunity only if a retry can still arrive.
    double loss = budget.timeout_ratio;
    if (budget.allow_retry && m.packet.kind == Kind::reliable &&
        remaining >= cost + budget.rto_ms / 1000)
      loss *= loss;
    return (m.utility > 0 ? m.utility : m.priority) * (1 - loss) *
           (1 + cost / remaining) / bytes;
  };
  auto best = pending_.end();
  for (auto i = pending_.begin(); i != pending_.end(); ++i) {
    if (!eligible(*i, budget))
      continue;
    if (best == pending_.end()) {
      best = i;
      continue;
    }
    bool better = false;
    switch (policy) {
    case Policy::wfq: // Handled above.
    case Policy::fifo:
      break;
    case Policy::priority:
      better = i->priority > best->priority;
      break;
    case Policy::edf:
      better = i->deadline < best->deadline;
      break;
    case Policy::adaptive:
      better = score(*i) > score(*best);
      break;
    }
    if (better)
      best = i;
  }
  if (best == pending_.end())
    return {};
  return &*best;
}
std::optional<Message> Queue::take(Policy policy, Time now,
                                   const Budget &budget) {
  expire(now);
  auto chosen = candidate(policy, now, budget);
  if (!chosen)
    return {};
  auto best = pending_.begin() + (chosen - pending_.data());
  if (policy == Policy::wfq) {
    for (const auto &item : pending_)
      service_.try_emplace(item.stream, virtual_time_);
    auto &finish = service_.at(best->stream);
    finish += (best->packet.data.size() + 12.0) / best->priority;
    virtual_time_ = std::max(virtual_time_, finish);
  }
  auto m = std::move(*best);
  pending_.erase(best);
  retire_idle_streams();
  return m;
}
} // namespace pulse

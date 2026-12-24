#include "pulseroute/pulse.hpp"
#include <algorithm>
namespace pulse {
void Queue::expire(Time now) {
  stats_.expired += std::erase_if(
      pending_, [now](const Message &m) { return m.deadline <= now; });
}
bool Queue::push(Message m, Time now) {
  expire(now);
  if (m.packet.data.empty() || m.packet.data.size() > max_payload ||
      !m.priority || m.deadline <= now) {
    ++stats_.rejected;
    return false;
  }
  if (m.replacement_key) {
    auto old =
        std::find_if(pending_.begin(), pending_.end(), [&](const auto &item) {
          return item.replacement_key == m.replacement_key;
        });
    if (old != pending_.end()) {
      pending_.erase(old);
      ++stats_.replaced;
    }
  }
  if (pending_.size() >= capacity_) {
    ++stats_.rejected;
    return false;
  }
  pending_.push_back(std::move(m));
  return true;
}
std::optional<Message> Queue::take(Policy policy, Time now, uint32_t rate) {
  if (!rate)
    throw std::invalid_argument("zero rate");
  expire(now);
  if (pending_.empty())
    return {};
  // Prefer feasible messages, then reward value per byte and small slack.
  auto score = [&](const Message &m) {
    double bytes = m.packet.data.size() + 12;
    double remaining = std::chrono::duration<double>(m.deadline - now).count();
    double cost = 8 * bytes / rate;
    if (cost > remaining)
      return -cost;
    return m.priority * (1 + cost / remaining) / bytes;
  };
  auto best = pending_.begin();
  for (auto i = best + 1; i != pending_.end(); ++i) {
    bool better = false;
    switch (policy) {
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
  auto m = std::move(*best);
  pending_.erase(best);
  return m;
}
} // namespace pulse

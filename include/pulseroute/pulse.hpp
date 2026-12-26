#pragma once
#include <chrono>
#include <cstdint>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace pulse {
using Clock = std::chrono::steady_clock;
using Time = Clock::time_point;
using namespace std::chrono_literals;
constexpr size_t max_payload = 1188;
enum class Kind : uint8_t { data, ack, reliable };
struct Packet {
  uint32_t id;
  std::string data;
  Kind kind = Kind::data;
  bool operator==(const Packet &) const = default;
};
std::string encode(const Packet &);
Packet decode(std::string_view);

// Each endpoint owns one loopback socket with an optional fixed port.
class Endpoint {
  int fd_;

public:
  explicit Endpoint(uint16_t port = 0);
  int native_handle() const { return fd_; }
  std::optional<Packet> try_receive(uint16_t *source = nullptr) const;
  ~Endpoint();
  Endpoint(const Endpoint &) = delete;
  Endpoint &operator=(const Endpoint &) = delete;
  uint16_t port() const;
  void send(uint16_t destination, const Packet &) const;
  std::optional<Packet> receive(std::chrono::milliseconds timeout) const;
};

enum class Policy { fifo, priority, edf, adaptive, wfq };
struct Message {
  Packet packet;
  Time deadline;
  uint8_t priority;
  std::optional<uint32_t> replacement_key{};
  uint32_t stream = 0;
  Time queued_at{};
  double utility = 0; // Zero uses the priority as the utility weight.
};
struct Budget {
  uint32_t bps;
  size_t bytes = 1200;
  double delay_ms = 0;
  double timeout_ratio = 0;
  double rto_ms = 0;
  bool allow_reliable = true;
  bool allow_retry = true;
};
enum class Admission { accepted, replaced, full, invalid };
struct Stats {
  size_t expired = 0, replaced = 0, rejected = 0;
};
class Queue {
  std::vector<Message> pending_;
  size_t capacity_;
  Stats stats_;
  // Virtual service already received by each backlogged stream.
  double virtual_time_ = 0;
  std::map<uint32_t, double> service_;
  void retire_idle_streams();

public:
  void expire(Time);
  explicit Queue(size_t capacity = 256) : capacity_(capacity) {}
  Admission try_push(const Message &, Time);
  bool push(const Message &m, Time now) {
    auto result = try_push(m, now);
    return result == Admission::accepted || result == Admission::replaced;
  }
  bool full() const { return pending_.size() >= capacity_; }
  size_t available() const { return capacity_ - pending_.size(); }
  size_t size() const { return pending_.size(); }
  Time earliest_deadline() const;
  // Call expire(now) first. Mutating the queue invalidates the result.
  const Message *candidate(Policy, Time, const Budget &) const;
  bool fits(const Budget &) const;
  std::optional<Message> take(Policy, Time, const Budget &);
  std::optional<Message> take(Policy, Time, uint32_t bits_per_second);
  Stats stats() const { return stats_; }
};
} // namespace pulse

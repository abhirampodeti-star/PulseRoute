#pragma once
#include <chrono>
#include <cstdint>
#include <optional>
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

enum class Policy { fifo, priority, edf, adaptive };
struct Message {
  Packet packet;
  Time deadline;
  uint8_t priority;
  std::optional<uint32_t> replacement_key{};
};
struct Stats {
  size_t expired = 0, replaced = 0, rejected = 0;
};
class Queue {
  std::vector<Message> pending_;
  size_t capacity_;
  Stats stats_;
  void expire(Time);

public:
  explicit Queue(size_t capacity = 256) : capacity_(capacity) {}
  bool push(Message, Time);
  std::optional<Message> take(Policy, Time, uint32_t bits_per_second);
  Stats stats() const { return stats_; }
};
} // namespace pulse

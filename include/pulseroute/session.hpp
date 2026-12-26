#pragma once
#include "reliability.hpp"

namespace pulse {
// One unidirectional session on loopback. Poll both peers from an event loop.
enum class State { idle, opening, open, closing, closed, failed };
struct MessageOptions {
  uint32_t stream = 0;
  uint8_t priority = 1;
  std::chrono::milliseconds lifetime{1000};
  bool reliable = true;
  bool replace = false;
  double utility = 0; // Defaults to priority.
};
struct Delivery {
  uint32_t stream;
  std::string payload;
};

constexpr size_t fragment_payload = max_payload - 20;
constexpr size_t max_fragments = 64;
constexpr uint32_t session_frames = 4096;

class Client {
  Endpoint socket_;
  Queue queue_{128};
  Window window_{3, 200ms, RetryPolicy::estimated_arrival};
  State state_ = State::idle;
  Policy policy_;
  uint16_t port_ = 0;
  uint32_t session_ = 0, next_ = 0;
  unsigned control_acks_ = 0;
  void control(State state);

public:
  explicit Client(Policy policy = Policy::adaptive) : policy_(policy) {}
  void connect(uint16_t port);
  Admission send(std::string_view payload, MessageOptions options = {});
  void poll();
  bool drained() const;
  bool close();
  State state() const { return state_; }
  int native_handle() const { return socket_.native_handle(); }
  Time wake() { return window_.wake(queue_, Clock::now()); }
  const Window &window() const { return window_; }
  Stats queue_stats() const { return queue_.stats(); }
};

class SessionReceiver {
  struct Assembly {
    uint32_t stream;
    Kind kind;
    size_t count, received = 0;
    std::vector<std::string> parts;
  };
  Endpoint socket_;
  State state_ = State::idle;
  uint16_t peer_ = 0;
  uint32_t session_ = 0;
  std::map<uint32_t, Assembly> messages_;
  std::optional<Delivery> accept(const Packet &packet, uint16_t source);

public:
  explicit SessionReceiver(uint16_t port = 0) : socket_(port) {}
  uint16_t port() const { return socket_.port(); }
  int native_handle() const { return socket_.native_handle(); }
  State state() const { return state_; }
  std::optional<Delivery> poll();
};
} // namespace pulse

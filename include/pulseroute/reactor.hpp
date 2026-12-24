#pragma once
#include "pulse.hpp"
namespace pulse {
// Single-threaded, level-triggered. A watched endpoint must outlive the
// reactor.
class Reactor {
  struct Descriptor {
    int value;
    explicit Descriptor(int fd);
    ~Descriptor();
    Descriptor(const Descriptor &) = delete;
    Descriptor &operator=(const Descriptor &) = delete;
  };
  Descriptor events_, timer_;
  void watch(int fd);

public:
  enum class Event { readable, timeout };
  explicit Reactor(const Endpoint *endpoint = nullptr);
  void arm(std::chrono::milliseconds delay);
  Event wait();
};
} // namespace pulse

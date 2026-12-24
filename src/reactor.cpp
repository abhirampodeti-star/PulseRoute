#include "pulseroute/reactor.hpp"
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <system_error>
#include <unistd.h>
namespace pulse {
namespace {
void check(int rc, const char *operation) {
  if (rc < 0)
    throw std::system_error(errno, std::generic_category(), operation);
}
} // namespace
Reactor::Descriptor::Descriptor(int fd) : value(fd) {
  check(fd, "create reactor descriptor");
}
Reactor::Descriptor::~Descriptor() { close(value); }
Reactor::Reactor(const Endpoint *endpoint)
    : events_(epoll_create1(EPOLL_CLOEXEC)),
      timer_(timerfd_create(CLOCK_MONOTONIC, TFD_NONBLOCK | TFD_CLOEXEC)) {
  watch(timer_.value);
  if (endpoint)
    watch(endpoint->native_handle());
}
void Reactor::watch(int fd) {
  epoll_event event{};
  event.events = EPOLLIN;
  event.data.fd = fd;
  check(epoll_ctl(events_.value, EPOLL_CTL_ADD, fd, &event), "epoll_ctl");
}
void Reactor::arm(std::chrono::milliseconds delay) {
  if (delay <= 0ms)
    throw std::invalid_argument("timer delay must be positive");
  itimerspec spec{};
  spec.it_value.tv_sec = delay.count() / 1000;
  spec.it_value.tv_nsec = (delay.count() % 1000) * 1000000;
  check(timerfd_settime(timer_.value, 0, &spec, nullptr), "timerfd_settime");
}
Reactor::Event Reactor::wait() {
  for (;;) {
    epoll_event ready[2]{};
    int n = epoll_wait(events_.value, ready, 2, -1);
    if (n < 0 && errno == EINTR)
      continue;
    check(n, "epoll_wait");
    // Service an elapsed deadline even when the socket stays busy.
    for (int i = 0; i < n; ++i) {
      if (ready[i].events & (EPOLLERR | EPOLLHUP))
        throw std::runtime_error("reactor descriptor error");
      if (ready[i].data.fd != timer_.value)
        continue;
      uint64_t ticks;
      ssize_t bytes;
      do {
        bytes = read(timer_.value, &ticks, sizeof ticks);
      } while (bytes < 0 && errno == EINTR);
      check(bytes, "read timerfd");
      if (bytes != sizeof ticks)
        throw std::runtime_error("short timer read");
      return Event::timeout;
    }
    if (n)
      return Event::readable;
  }
}
} // namespace pulse

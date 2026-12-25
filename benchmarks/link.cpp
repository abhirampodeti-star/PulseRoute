#include "link.hpp"
#include <algorithm>
#include <poll.h>
#include <sys/socket.h>
#include <system_error>

namespace bench {
Link::Link(std::vector<Profile> profiles, unsigned seed,
           Clock::duration duration, int tx, int rx)
    : profiles_(std::move(profiles)), seed_(seed), duration_(duration),
      sockets_{tx, rx}, origin_(Clock::now()) {}

// Counter-based draws pair the same ID, attempt and direction across policies.
// A dropped or skipped packet cannot shift the random sequence for other IDs.
static uint64_t mix(uint64_t x) {
  x += 0x9e3779b97f4a7c15ULL;
  x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
  x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
  return x ^ (x >> 31);
}
void Link::send(const Packet &p, unsigned attempt) {
  bool ack = p.kind == Kind::ack;
  auto wire = encode(p);
  if (!simulated()) {
    auto n = ::send(sockets_[ack], wire.data(), wire.size(), MSG_DONTWAIT);
    if (n < 0)
      throw std::system_error(errno, std::generic_category(), "UDP send");
    if (size_t(n) != wire.size())
      throw std::runtime_error("short datagram");
    return;
  }
  auto index =
      std::min(profiles_.size() - 1,
               size_t((now - Time{}) * int(profiles_.size()) / duration_));
  auto profile = profiles_[index];
  auto &finish = free_[ack];
  auto bits = wire.size() * 8ULL;
  finish = std::max(now, finish) +
           std::chrono::nanoseconds((bits * 1000000 + profile.kbps - 1) /
                                    profile.kbps);
  uint64_t key = (uint64_t(seed_) << 32) | (uint64_t(p.id) << 5) |
                 (attempt << 2) | (ack << 1);
  if (p.id & (1u << 31))
    key = mix(key ^ 0x64e6f0b65a91c321ULL);
  if (mix(key) % 1000000 < profile.loss_ppm) {
    ++drops;
    return;
  }
  auto delay = profile.delay_us - profile.jitter_us +
               mix(key + 1) % (2 * profile.jitter_us + 1);
  arrivals_[ack].emplace(finish + std::chrono::microseconds(delay),
                         Datagram{decode(wire), attempt});
}
std::optional<Datagram> Link::receive(bool ack) {
  if (simulated()) {
    auto &a = arrivals_[ack];
    if (a.empty() || a.begin()->first > now)
      return {};
    return a.extract(a.begin()).mapped();
  }
  std::array<char, 1201> buf;
  auto n = recv(sockets_[!ack], buf.data(), buf.size(), MSG_DONTWAIT);
  if (n < 0) {
    if (errno == EAGAIN || errno == EINTR)
      return {};
    throw std::system_error(errno, std::generic_category(), "UDP receive");
  }
  return Datagram{decode({buf.data(), size_t(n)}), 0};
}
void Link::advance(Time wake, Link *other) {
  if (other && simulated() != other->simulated())
    throw std::invalid_argument("mixed clocks");
  if (simulated()) {
    for (auto &a : arrivals_)
      if (!a.empty())
        wake = std::min(wake, a.begin()->first);
    if (other) {
      for (auto &a : other->arrivals_)
        if (!a.empty())
          wake = std::min(wake, a.begin()->first);
      other->now = wake;
    }
    if (wake <= now)
      throw std::logic_error("virtual clock did not advance");
    now = wake;
    return;
  }
  auto left = wake - Time{} - (Clock::now() - origin_);
  if (left > Clock::duration::zero()) {
    auto seconds = std::chrono::duration_cast<std::chrono::seconds>(left);
    timespec ts{
        seconds.count(),
        std::chrono::duration_cast<std::chrono::nanoseconds>(left - seconds)
            .count()};
    pollfd fds[4] = {{sockets_[0], POLLIN, 0}, {sockets_[1], POLLIN, 0}};
    if (other) {
      fds[2] = {other->sockets_[0], POLLIN, 0};
      fds[3] = {other->sockets_[1], POLLIN, 0};
    }
    if (ppoll(fds, other ? 4 : 2, &ts, nullptr) < 0 && errno != EINTR)
      throw std::system_error(errno, std::generic_category(), "ppoll");
  }
  now = Time{} + (Clock::now() - origin_);
  if (other)
    other->now = now;
}
} // namespace bench

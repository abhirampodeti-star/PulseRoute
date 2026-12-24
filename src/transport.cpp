#include "pulseroute/pulse.hpp"
#include <arpa/inet.h>
#include <array>
#include <climits>
#include <poll.h>
#include <system_error>
#include <unistd.h>

namespace pulse {
namespace {
void check(int rc, const char *operation) {
  if (rc < 0)
    throw std::system_error(errno, std::generic_category(), operation);
}
sockaddr_in address(uint16_t port) {
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(port);
  addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  return addr;
}
} // namespace
std::string encode(const Packet &p) {
  if ((p.kind == Kind::ack) != p.data.empty() || p.kind > Kind::reliable ||
      p.data.size() > max_payload)
    throw std::invalid_argument("payload length");
  std::string wire = "PRTE";
  wire.push_back(1);
  wire.push_back(static_cast<char>(p.kind));
  auto append = [&](uint32_t n, int bytes) {
    for (int i = bytes - 1; i >= 0; --i)
      wire.push_back(static_cast<char>((n >> (8 * i)) & 255));
  };
  append(p.id, 4);
  append(p.data.size(), 2);
  return wire + p.data;
}
Packet decode(std::string_view wire) {
  if (wire.size() < 12 || wire.size() > 1200 || wire.substr(0, 4) != "PRTE" ||
      wire[4] != 1 || uint8_t(wire[5]) > 2 ||
      ((wire[5] == 1) != (wire.size() == 12)))
    throw std::invalid_argument("bad header or size");
  auto read = [&](size_t pos, size_t count) {
    uint32_t n = 0;
    for (unsigned char c : wire.substr(pos, count))
      n = (n << 8) | c;
    return n;
  };
  if (read(10, 2) != wire.size() - 12)
    throw std::invalid_argument("length mismatch");
  return {read(6, 4), std::string(wire.substr(12)), Kind(uint8_t(wire[5]))};
}
Endpoint::Endpoint(uint16_t port)
    : fd_(socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0)) {
  check(fd_, "socket");
  auto local = address(port);
  if (bind(fd_, reinterpret_cast<sockaddr *>(&local), sizeof local) < 0) {
    int error = errno;
    close(fd_);
    throw std::system_error(error, std::generic_category(), "bind");
  }
}
Endpoint::~Endpoint() { close(fd_); }
uint16_t Endpoint::port() const {
  sockaddr_in local{};
  socklen_t len = sizeof local;
  check(getsockname(fd_, reinterpret_cast<sockaddr *>(&local), &len),
        "getsockname");
  return ntohs(local.sin_port);
}
void Endpoint::send(uint16_t dest, const Packet &p) const {
  auto wire = encode(p);
  auto addr = address(dest);
  int n;
  do {
    n = sendto(fd_, wire.data(), wire.size(), 0,
               reinterpret_cast<sockaddr *>(&addr), sizeof addr);
  } while (n < 0 && errno == EINTR);
  check(n, "sendto");
  if (size_t(n) != wire.size())
    throw std::runtime_error("short UDP send");
}
std::optional<Packet>
Endpoint::receive(std::chrono::milliseconds timeout) const {
  if (timeout.count() < 0 || timeout.count() > INT_MAX)
    throw std::invalid_argument("timeout");
  auto end = Clock::now() + timeout;
  pollfd pfd{fd_, POLLIN, 0};
  do {
    auto remaining =
        std::chrono::ceil<std::chrono::milliseconds>(end - Clock::now());
    int ready = poll(&pfd, 1, std::max(0, int(remaining.count())));
    if (ready < 0 && errno == EINTR)
      continue;
    check(ready, "poll");
    if (!ready)
      return {};
    if (auto packet = try_receive())
      return packet;
  } while (Clock::now() < end);
  return {};
}
std::optional<Packet> Endpoint::try_receive(uint16_t *source) const {
  std::array<char, 1201> buf;
  sockaddr_in peer{};
  socklen_t len = sizeof peer;
  auto n = recvfrom(fd_, buf.data(), buf.size(), 0,
                    reinterpret_cast<sockaddr *>(&peer), &len);
  if (n < 0 && (errno == EAGAIN || errno == EINTR))
    return {};
  check(n, "recvfrom");
  if (peer.sin_addr.s_addr != htonl(INADDR_LOOPBACK))
    throw std::invalid_argument("unexpected address");
  if (source)
    *source = ntohs(peer.sin_port);
  return decode({buf.data(), size_t(n)});
}
} // namespace pulse

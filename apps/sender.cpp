#include "args.hpp"
#include "pulseroute/reactor.hpp"
#include "pulseroute/reliability.hpp"
#include <iomanip>
#include <iostream>
using namespace pulse;
int main(int argc, char **argv) try {
  if (argc > 5)
    throw std::invalid_argument(
        "sender [port [interval_ms [max_retries [initial_rto_ms]]]]");
  int port = argc > 1 ? number(argv[1], 1, 65535) : 9000;
  auto interval =
      std::chrono::milliseconds(argc > 2 ? number(argv[2], 1, 1000) : 100);
  Window window(
      argc > 3 ? number(argv[3], 0, 20) : 3,
      std::chrono::milliseconds(argc > 4 ? number(argv[4], 10, 5000) : 200));
  Endpoint socket;
  Reactor loop(&socket);
  Queue q;
  auto start = Clock::now();
  q.push({{1, "diagnostics", Kind::reliable}, start + 30s, 1}, start);
  q.push({{2, "gps-old"}, start + 10s, 4, 42}, start);
  q.push({{3, "gps-new"}, start + 10s, 4, 42}, start);
  q.push({{4, "brake", Kind::reliable}, start + 5s, 10}, start);
  int sent = 0;
  Time next = start;
  while (next != Time::max() || !window.empty()) {
    auto now = Clock::now();
    window.service(now, [&](const Packet &p) {
      socket.send(port, p);
      std::cout << "RETRY " << p.id << std::endl;
    });
    if (now >= next) {
      auto m = q.take(Policy::adaptive, now, 80000);
      if (m) {
        auto sent_at = Clock::now();
        socket.send(port, m->packet);
        window.track(*m, sent_at);
        std::cout << "TX " << m->packet.id << " " << m->packet.data
                  << std::endl;
        ++sent;
      }
      next = (!m || sent == 3) ? Time::max() : Clock::now() + interval;
    }
    auto wake = std::min(next, window.next());
    if (wake == Time::max())
      break;
    auto delay =
        std::chrono::ceil<std::chrono::milliseconds>(wake - Clock::now());
    if (delay <= 0ms)
      continue;
    loop.arm(delay);
    if (loop.wait() == Reactor::Event::readable) {
      for (int i = 0; i < 32; ++i) {
        try {
          uint16_t source;
          auto p = socket.try_receive(&source);
          if (!p)
            break;
          if (source == port)
            window.acknowledge(*p, Clock::now());
        } catch (const std::invalid_argument &) {
          continue;
        }
      }
    }
  }
  std::cout << "DONE sent=" << sent << " replaced=" << q.stats().replaced
            << " expired=" << q.stats().expired + window.expired
            << " acked=" << window.acked << " retries=" << window.retried
            << " exhausted=" << window.exhausted << '\n';
  const auto &net = window.monitor();
  std::cout << std::fixed << std::setprecision(3)
            << "NET samples=" << net.samples();
  if (net.samples())
    std::cout << " last_ms=" << net.last_ms() << " srtt_ms=" << net.srtt_ms()
              << " rttvar_ms=" << net.variation_ms();
  std::cout << " rto_ms=" << net.rto().count() << " timeouts=" << net.timeouts()
            << " timeout_ratio=" << net.timeout_ratio() << '\n';
  return sent == 3 && window.acked == 2 ? 0 : 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

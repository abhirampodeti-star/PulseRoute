#include "args.hpp"
#include "pulseroute/reactor.hpp"
#include "pulseroute/reliability.hpp"
#include <iomanip>
#include <iostream>
using namespace pulse;
int main(int argc, char **argv) try {
  if (argc > 6)
    throw std::invalid_argument("sender [port [interval_ms [max_retries "
                                "[initial_rto_ms [bulk_count]]]]]");
  int port = argc > 1 ? number(argv[1], 1, 65535) : 9000;
  auto interval =
      std::chrono::milliseconds(argc > 2 ? number(argv[2], 1, 1000) : 100);
  Window window(
      argc > 3 ? number(argv[3], 0, 20) : 3,
      std::chrono::milliseconds(argc > 4 ? number(argv[4], 10, 5000) : 200));
  Endpoint socket;
  Reactor loop(&socket);
  const int bulk = argc > 5 ? number(argv[5], 1, 10000) : 0;
  Queue q(16);
  int produced = 0;
  unsigned stalls = 0;
  bool stalled = false;
  auto start = Clock::now();
  if (!bulk) {
    q.push({{1, "diagnostics", Kind::reliable}, start + 30s, 1}, start);
    q.push({{2, "gps-old"}, start + 10s, 4, 42}, start);
    q.push({{3, "gps-new"}, start + 10s, 4, 42}, start);
    q.push({{4, "brake", Kind::reliable}, start + 5s, 10}, start);
  }
  int sent = 0;
  Time next = start;
  while (produced < bulk || q.size() || !window.empty() ||
         window.control().inflight()) {
    auto now = Clock::now();
    window.service(now, [&](const Packet &p) {
      socket.send(port, p);
      std::cout << "RETRY " << p.id << std::endl;
    });
    q.expire(now);
    // Bounded producer. Advance the ID only when admission succeeds.
    while (produced < bulk && !q.full()) {
      Message m{{uint32_t(produced + 1), std::string(max_payload, 'B'),
                 Kind::reliable},
                now + 30s,
                1};
      if (q.try_push(m, now) != Admission::accepted)
        throw std::logic_error("bulk admission");
      ++produced;
    }
    if (now >= next && q.size()) {
      bool sent_now = window.dispatch(q, Clock::now(), [&](const Packet &p) {
        socket.send(port, p);
        std::cout << "TX " << p.id << " " << (bulk ? "bulk" : p.data)
                  << std::endl;
      });
      if (sent_now) {
        ++sent;
        next = Clock::now() + interval;
      }
    }
    bool blocked = q.size() && !q.fits(window.budget());
    if (blocked && !stalled)
      ++stalls;
    stalled = blocked;
    auto wake = window.wake(q, next);
    if (produced < bulk && !q.size())
      continue;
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
  const auto &cc = window.control();
  std::cout << "FLOW cwnd_bytes=" << cc.cwnd()
            << " inflight_bytes=" << cc.inflight()
            << " peak_bytes=" << cc.peak() << " reductions=" << cc.reductions()
            << " stalls=" << stalls
            << " delivery_bps=" << uint64_t(cc.delivery_bps())
            << " pacing_bps=" << cc.pacing_bps(net) << '\n';
  std::cout << std::fixed << std::setprecision(3)
            << "NET samples=" << net.samples();
  if (net.samples())
    std::cout << " last_ms=" << net.last_ms() << " srtt_ms=" << net.srtt_ms()
              << " rttvar_ms=" << net.variation_ms()
              << " jitter_ms=" << net.jitter_ms();
  std::cout << " queue_ms=" << window.mean_queue_ms
            << " rto_ms=" << net.rto().count() << " timeouts=" << net.timeouts()
            << " timeout_ratio=" << net.timeout_ratio() << '\n';
  return sent == (bulk ? bulk : 3) && window.acked == unsigned(bulk ? bulk : 2)
             ? 0
             : 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

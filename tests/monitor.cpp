#include "pulseroute/reliability.hpp"
#include <iostream>
using namespace pulse;

void check(bool condition) {
  if (!condition)
    throw std::runtime_error("monitor assertion failed");
}

int main(int argc, char **argv) try {
  check(argc == 2);
  std::string_view test = argv[1];
  Time start{};
  Window w(3, 200ms);
  const auto &net = w.monitor();
  Message first{{1, "first", Kind::reliable}, start + 30s, 1};
  Message second{{2, "second", Kind::reliable}, start + 30s, 1};
  Packet ack{1, "", Kind::ack};
  w.track(first, start);
  auto send = [](const Packet &) {};
  if (test == "rtt") {
    check(net.samples() == 0 && net.rto() == 200ms);
    w.acknowledge(ack, start + 100ms);
    check(net.samples() == 1 && net.srtt_ms() == 100 &&
          net.variation_ms() == 50 && net.rto() == 300ms);
    w.track(second, start + 110ms);
    check(w.next() == start + 410ms);
    w.acknowledge({2, "", Kind::ack}, start + 250ms);
    check(net.jitter_ms() == 2.5);
    check(net.last_ms() == 140 && net.srtt_ms() == 105 &&
          net.variation_ms() == 47.5 && net.rto() == 295ms);
  } else if (test == "bounds") {
    NetworkMonitor fast(200ms), slow(200ms);
    fast.on_ack(250us, false);
    slow.on_ack(2s, false);
    check(fast.srtt_ms() == 0.25 && fast.rto() == 50ms && slow.rto() == 5000ms);
  } else if (test == "karn") {
    w.service(start + 200ms, send);
    w.acknowledge(ack, start + 205ms);
    w.acknowledge(ack, start + 206ms);
    check(w.acked == 1 && net.samples() == 0 && net.rto() == 200ms &&
          net.timeout_ratio() == 0.5);
  } else if (test == "backoff") {
    for (auto due : {200ms, 600ms, 1400ms, 3000ms}) {
      check(w.next() == start + due);
      w.service(start + due, send);
    }
    check(w.empty() && w.exhausted == 1 && net.timeouts() == 4 &&
          net.timeout_ratio() == 1);
    Window capped(1, 4000ms);
    capped.track(first, start);
    capped.service(start + 4s, send);
    check(capped.next() == start + 9s);
  } else if (test == "independent") {
    w.track(second, start + 1ms);
    w.acknowledge(ack, start + 2ms);
    check(net.rto() == 50ms && w.next() == start + 201ms);
    w.service(start + 201ms, send);
    check(w.next() == start + 601ms);
    w.acknowledge({2, "", Kind::ack}, start + 202ms);
    check(net.samples() == 1 && net.last_ms() == 2 &&
          net.timeout_ratio() == 1.0 / 3);
  } else if (test == "censored") {
    w.service(first.deadline, send);
    check(w.expired == 1 && !net.samples() && !net.timeouts() &&
          !net.timeout_ratio());
  } else
    return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

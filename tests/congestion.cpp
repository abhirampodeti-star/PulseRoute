#include "pulseroute/reliability.hpp"
#include <iostream>
using namespace pulse;
static void check(bool ok) {
  if (!ok)
    throw std::runtime_error("congestion check failed");
}
int main(int argc, char **argv) try {
  check(argc == 2);
  std::string_view test = argv[1];
  Window w(2, 200ms);
  const auto &c = w.control();
  Queue q;
  Time t{};
  auto packet = [&](uint32_t id) {
    return Message{
        {id, std::string(max_payload, 'x'), Kind::reliable}, t + 5s, 1};
  };
  auto ack = [&](uint32_t id, Time now) {
    w.acknowledge({id, "", Kind::ack}, now);
  };
  int sends = 0;
  auto send = [&](const Packet &) { ++sends; };
  if (test == "additive") {
    for (unsigned i = 1; i <= 4; ++i)
      w.track(packet(i), t);
    check(c.available() == 0);
    for (unsigned i = 1; i <= 3; ++i)
      ack(i, t + 100ms);
    check(c.cwnd() == 4800);
    ack(4, t + 100ms);
    ack(4, t + 110ms);
    check(c.cwnd() == 6000 && c.inflight() == 0 && c.peak() == 4800);
  } else if (test == "reduction") {
    for (unsigned i = 1; i <= 4; ++i)
      w.track(packet(i), t);
    w.service(t + 200ms, send);
    check(c.cwnd() == 2400 && c.reductions() == 1 && c.inflight() == 1200 &&
          sends == 1);
    w.service(t + 201ms, send);
    check(sends == 1);
    w.service(t + 250ms, send);
    check(sends == 2 && !c.available());
    w.service(t + 600ms, send);
    check(c.cwnd() == 1200 && c.reductions() == 2 && c.inflight() == 1200 &&
          sends == 2);
    w.service(t + 650ms, send);
    check(c.cwnd() == 1200 && c.reductions() == 2 && sends == 3);
  } else if (test == "overcommitted") {
    for (unsigned i = 1; i <= 4; ++i)
      w.track(packet(i), t + i * 25ms);
    w.service(t + 225ms, send);
    check(c.cwnd() == 2400 && c.inflight() == 3600 && !c.available());
    q.push(packet(5), t + 225ms);
    check(!w.dispatch(q, t + 225ms, send) && sends == 0);
    check(w.wake(q, t) == t + 250ms);
    ack(2, t + 226ms);
    check(!c.available());
    ack(3, t + 227ms);
    w.service(t + 227ms, send);
    check(sends == 1 && c.inflight() == 2400 &&
          !w.dispatch(q, t + 227ms, send));
  } else if (test == "late_ack") {
    w.track(packet(1), t);
    w.track(packet(2), t);
    w.service(t + 200ms, send);
    ack(2, t + 201ms);
    check(c.inflight() == 1200 && w.acked == 1 && w.monitor().samples() == 0);
    ack(1, t + 202ms);
    check(w.empty() && !c.inflight() && !c.delivery_bps());
  } else if (test == "pacing") {
    q.push(packet(1), t);
    q.push(packet(2), t);
    check(w.dispatch(q, t, send));
    check(c.ready() == t + 25ms);
    check(!w.dispatch(q, t + 24ms, send) && q.size() == 1);
    check(w.dispatch(q, t + 25ms, send));
    ack(1, t + 100ms);
    check(c.delivery_bps() == 96000 && w.budget().bps == 120000);
    ack(2, t + 125ms);
    check(c.delivery_bps() == 108000 && w.budget().bps == 135000);
  } else if (test == "best_effort") {
    auto gps = packet(1);
    gps.packet.kind = Kind::data;
    for (int i = 0; i < 4; ++i)
      w.track(gps, t);
    auto urgent = packet(5);
    urgent.priority = 255;
    q.push(urgent, t);
    check(!w.dispatch(q, t + 50ms, send) && q.size() == 1);
    check(w.wake(q, t) == t + 100ms);
    w.service(t + 100ms, send);
    check(c.inflight() == 0 && c.cwnd() == 4800 && w.acked == 0);
    check(w.dispatch(q, t + 100ms, send));
    w.service(t + 5s, send);
    check(!c.inflight() && w.expired == 1);
  } else if (test == "backpressure") {
    Queue small(1);
    auto a = packet(1), b = packet(2);
    a.replacement_key = 1;
    check(small.try_push(a, t) == Admission::accepted && small.full());
    check(small.try_push(b, t) == Admission::full &&
          b.packet.data.size() == max_payload);
    b.replacement_key = 1;
    check(small.try_push(b, t) == Admission::replaced);
    check(!small.take(Policy::adaptive, t, Budget{80000, 1199}));
    check(small.take(Policy::adaptive, t, Budget{80000, 1200})
              .value()
              .packet.id == 2);
    check(small.try_push(a, t + 6s) == Admission::invalid);
  } else if (test == "utility") {
    Message urgent{{1, "alarm"}, t + 10ms, 10};
    Message other{{2, "other", Kind::reliable}, t + 1s, 9};
    auto choose = [&](Budget budget) {
      Queue queue;
      queue.push(urgent, t);
      queue.push(other, t);
      return queue.take(Policy::adaptive, t, budget).value().packet.id;
    };
    check(choose({1000000}) == 1);
    check(choose({1000000, 1200, 20}) == 2);
    check(choose({1000000, 1200, 0, 0.5, 200}) == 2);
    check(choose({1000000, 1200, 0, 0.5, 200, true, false}) == 1);
    check(choose({10000}) == 2);
  } else
    return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

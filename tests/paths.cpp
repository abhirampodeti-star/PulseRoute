#include "pulseroute/multipath.hpp"
#include <iostream>
using namespace pulse;
namespace {
void check(bool condition) {
  if (!condition)
    throw std::runtime_error("multipath invariant failed");
}
Packet ack(const Transmission &tx) { return {tx.packet.id, "", Kind::ack}; }
} // namespace
int main(int argc, char **argv) try {
  check(argc == 2);
  std::string_view test = argv[1];
  Time t{};
  Multipath m(test == "replica" || test == "limits" ? Routing::redundant
                                                    : Routing::adaptive);
  auto probes = m.poll(t);
  check(probes.size() == 2 && probes[0].path == 0 && probes[1].path == 1);
  PathReceiver rx;
  for (auto &p : probes) {
    auto r = rx.accept(p.packet);
    check(!r.deliver && r.ack == ack(p));
  }
  Message msg{{1, "alert", Kind::reliable}, t + 2s, 100};
  if (test == "recovery") {
    auto retry = m.poll(t + 800ms);
    check(retry.size() == 2);
    m.acknowledge(1, ack(retry[1]), t + 810ms);
    auto refresh = m.poll(t + 1600ms);
    check(!m.route(0).up && m.route(0).failures == 1 && refresh.size() == 2);
    m.submit(msg, t + 1601ms);
    auto sent = m.poll(t + 1601ms);
    check(sent.size() == 1 && sent[0].path == 1);
    m.acknowledge(0, ack(probes[0]), t + 1602ms);
    check(!m.route(0).up);
    m.acknowledge(0, ack(refresh[0]), t + 1610ms);
    check(m.route(0).up && m.route(0).recoveries == 1);
    return 0;
  }
  m.acknowledge(0, ack(probes[1]), t + 1ms);
  check(!m.route(0).window.monitor().samples());
  m.acknowledge(0, ack(probes[0]), t + 10ms);
  m.acknowledge(1, ack(probes[1]), t + 80ms);
  if (test == "estimates") {
    check(m.route(0).window.monitor().srtt_ms() == 10 &&
          m.route(1).window.monitor().srtt_ms() == 80);
    msg.deadline = t + 120ms;
    m.submit(msg, t + 100ms);
    auto sent = m.poll(t + 100ms);
    check(sent.size() == 1 && sent[0].path == 0);
    check(!m.route(1).window.control().inflight());
    m.acknowledge(1, ack(sent[0]), t + 101ms);
    check(!m.stats().confirmed);
    m.poll(t + 120ms);
    check(m.stats().expired == 1 && !m.route(0).window.control().inflight());
  } else if (test == "wait_for_fast") {
    Message bulk{{2, std::string(max_payload, 'L')}, t + 1s, 1};
    m.submit(bulk, t + 100ms);
    auto first = m.poll(t + 100ms);
    check(first.size() == 1 && first[0].path == 0);
    msg.deadline = t + 121ms;
    m.submit(msg, t + 101ms);
    check(m.poll(t + 101ms).empty());
    auto wake = m.wake(t + 101ms);
    check(wake > t + 101ms && wake < t + 121ms);
    auto sent = m.poll(wake);
    check(sent.size() == 1 && sent[0].path == 0 && sent[0].packet.id == 1);
  } else if (test == "replica") {
    m.submit(msg, t + 100ms);
    auto copies = m.poll(t + 100ms);
    check(copies.size() == 2 && copies[1].reason == Reason::replica);
    auto r1 = rx.accept(copies[1].packet), r2 = rx.accept(copies[0].packet);
    check(r1.deliver && !r2.deliver && r1.ack && r2.ack);
    m.acknowledge(copies[1].path, *r1.ack, t + 110ms);
    check(m.stats().confirmed == 1 &&
          m.route(copies[0].path).window.control().inflight() > 0);
    check(m.poll(t + 165ms).empty());
    check(m.route(0).window.control().inflight() == 0 &&
          m.route(0).window.control().cwnd() == 2400);
    check(m.route(1).window.control().cwnd() == 4800 &&
          m.stats().rerouted == 0);
  } else if (test == "limits") {
    msg.packet.id = probe_bit;
    check(m.submit(msg, t + 100ms) == Admission::invalid);
    msg.packet.id = 1;
    msg.priority = 15;
    m.submit(msg, t + 100ms);
    check(m.poll(t + 100ms).size() == 1);
    msg.packet.id = 2;
    msg.priority = 100;
    msg.packet.data.resize(257);
    m.submit(msg, t + 110ms);
    check(m.poll(t + 110ms).size() == 1);
    msg.packet.id = 3;
    msg.packet.data = "small";
    msg.deadline = t + 140ms;
    m.submit(msg, t + 120ms);
    check(m.poll(t + 120ms).size() == 1 && !m.stats().replicas);
  } else if (test == "late_migration") {
    m.submit(msg, t + 100ms);
    auto send = m.poll(t + 100ms);
    auto retry = m.poll(t + 150ms);
    check(send.at(0).path == 0 && retry.at(0).path == 1);
    m.acknowledge(0, ack(send[0]), t + 160ms);
    check(m.stats().confirmed == 1 &&
          m.route(0).window.monitor().samples() == 1);
    m.acknowledge(1, ack(retry[0]), t + 180ms);
    check(m.stats().confirmed == 1 &&
          m.route(1).window.control().inflight() == 0);
  } else if (test == "migration") {
    m.submit(msg, t + 100ms);
    auto first = m.poll(t + 100ms);
    check(first.size() == 1 && first[0].path == 0);
    auto retry = m.poll(t + 150ms);
    check(retry.size() == 1 && retry[0].reason == Reason::retry &&
          retry[0].path == 1);
    check(m.stats().rerouted == 1 &&
          m.route(0).window.monitor().timeouts() == 1);
    m.acknowledge(1, ack(retry[0]), t + 210ms);
    check(m.stats().confirmed == 1 &&
          m.route(1).window.monitor().samples() == 2);
  } else
    return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

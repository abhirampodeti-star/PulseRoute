#include "pulseroute/pulse.hpp"
#include "pulseroute/reliability.hpp"
#include <iostream>
using namespace pulse;
void require(bool ok) {
  if (!ok)
    throw std::runtime_error("check failed");
}
void invalid(auto f) {
  try {
    f();
  } catch (const std::invalid_argument &) {
    return;
  }
  require(false);
}
int main(int argc, char **argv) try {
  require(argc == 2);
  std::string name = argv[1];
  Packet p{0x01020304, std::string("a\0b", 3)};
  Time t{};
  Message a{{1, std::string(1000, 'a')}, t + 10ms, 5};
  Message b{{2, "b"}, t + 50ms, 10};
  Queue q(1);
  if (name == "ack") {
    Packet ack{4, "", Kind::ack};
    require(encode(ack).size() == 12 && decode(encode(ack)) == ack);
    invalid([] { encode({1, "bad", Kind::ack}); });
    invalid([] { encode({1, "", Kind::reliable}); });
    auto wire = encode(ack);
    wire[5] = 3;
    invalid([&] { decode(wire); });
  } else if (name == "deadline") {
    Window w(3, 5ms);
    a.packet.kind = Kind::reliable;
    w.track(a, t);
    w.track(b, t);
    require(w.next() == t + 5ms);
    int calls = 0;
    auto send = [&](const Packet &) { ++calls; };
    w.service(t + 5ms, send);
    w.service(t + 10ms, send);
    require(calls == 1 && w.empty() && w.expired == 1);
    w.acknowledge({1, "", Kind::ack}, t + 11ms);
    require(w.acked == 0);
  } else if (name == "selective") {
    Window w(0, 10ms);
    a.packet.kind = b.packet.kind = Kind::reliable;
    w.track(a, t);
    w.track(b, t);
    w.acknowledge({2, "", Kind::ack}, t + 1ms);
    w.acknowledge({2, "", Kind::ack}, t + 2ms);
    require(w.acked == 1 && !w.empty());
    w.acknowledge({1, "", Kind::ack}, t + 10ms);
    require(w.acked == 1 && w.expired == 1 && w.empty());
  } else if (name == "codec") {
    require(encode(p) == std::string("PRTE\1\0\1\2\3\4\0\3a\0b", 15));
    require(decode(encode(p)) == p);
    p.data.resize(max_payload);
    require(decode(encode(p)) == p);
  } else if (name == "malformed") {
    auto wire = encode(p);
    for (size_t i = 0; i < wire.size(); ++i)
      invalid([&] { decode(wire.substr(0, i)); });
    for (int i : {0, 4, 5, 11}) {
      auto modified = wire;
      modified[i] ^= 1;
      invalid([&] { decode(modified); });
    }
    invalid([] { encode({0, std::string(1189, 'x')}); });
  } else if (name == "udp") {
    Endpoint x, y;
    x.send(y.port(), p);
    require(y.receive(500ms) == p);
  } else if (name == "timeout") {
    Endpoint x;
    require(!x.receive(2ms));
  } else if (name == "expiry") {
    require(q.push(a, t));
    require(!q.take(Policy::fifo, t + 10ms, 1000));
    require(q.stats().expired == 1);
  } else if (name == "replacement") {
    a.replacement_key = b.replacement_key = 1;
    require(q.push(a, t) && q.push(b, t));
    require(q.take(Policy::fifo, t, 1000).value().packet == b.packet &&
            q.stats().replaced == 1);
  } else if (name == "invalid_replacement") {
    // An invalid update must leave a full queue's current value intact.
    a.replacement_key = b.replacement_key = 42;
    require(q.try_push(a, t) == Admission::accepted);
    b.priority = 0;
    require(q.try_push(b, t) == Admission::invalid);
    require(q.stats().replaced == 0 && q.stats().rejected == 1);
    require(q.take(Policy::fifo, t, 80000).value().packet == a.packet);
  } else if (name == "late_pending_ack") {
    // A timeout releases the original flight before the retry is sent.
    Window w(2, 5ms);
    b.packet.kind = Kind::reliable;
    w.track(b, t);
    w.advance(t + 5ms);
    require(w.outstanding(2) && w.control().inflight() == 0);
    w.acknowledge({2, "", Kind::ack}, t + 6ms);
    w.service(t + 7ms, [](const Packet &) { require(false); });
    require(w.empty() && w.acked == 1 && w.retried == 0);
    require(w.monitor().timeouts() == 1 && w.monitor().samples() == 0);
    require(w.control().inflight() == 0);
  } else if (name == "capacity") {
    require(q.push(a, t) && !q.push(b, t) && q.stats().rejected == 1);
  } else if (name == "policies") {
    for (auto [policy, id] : {std::pair{Policy::fifo, 1u},
                              {Policy::priority, 2u},
                              {Policy::edf, 1u},
                              {Policy::adaptive, 2u}}) {
      Queue pair;
      pair.push(a, t);
      pair.push(b, t);
      require(pair.take(policy, t, 80000).value().packet.id == id);
    }
  } else
    return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

#include "pulseroute/session.hpp"
#include <iostream>
#include <thread>
using namespace pulse;

namespace {
void check(bool ok) {
  if (!ok)
    throw std::runtime_error("session invariant failed");
}

void reassembly() {
  SessionReceiver receiver;
  Endpoint sender, stranger;
  // Construct frames independently of the implementation. Session 1, stream 7.
  const std::string prefix("PS\1\2\0\0\0\1\0\0\0\7", 12);
  Packet open{1, std::string("PS\1\1\0\0\0\1", 8), Kind::reliable};
  Packet first{2,
               prefix + std::string("\0\0\0\2\0\0\0\2", 8) +
                   std::string(fragment_payload, '\0'),
               Kind::reliable};
  Packet last{3, prefix + std::string("\0\0\0\2\0\1\0\2", 8) + "end",
              Kind::reliable};
  auto transfer = [&](Packet p, bool accepted) {
    sender.send(receiver.port(), p);
    auto msg = receiver.poll();
    auto ack = sender.receive(accepted ? 100ms : 1ms);
    if (accepted)
      check(ack == Packet{p.id, "", Kind::ack});
    else
      check(!ack);
    return msg;
  };
  check(!transfer(last, false));
  check(!transfer(open, true) && !transfer(open, true));
  stranger.send(receiver.port(), first);
  check(!receiver.poll() && !stranger.receive(1ms));
  auto bad = first;
  bad.data[19] = 65;
  check(!transfer(bad, false));
  bad = first;
  bad.data.resize(21);
  check(!transfer(bad, false));
  check(!transfer(last, true) && !transfer(last, true));
  auto overlapping = last;
  overlapping.data[15] = 3;
  overlapping.data[17] = 0;
  overlapping.data[19] = 1;
  check(!transfer(overlapping, false));
  auto msg = transfer(first, true);
  check(msg && msg->stream == 7 &&
        msg->payload == std::string(fragment_payload, '\0') + "end");
  check(!transfer(first, true) && !transfer(last, true));
  Packet close{session_frames + 2, std::string("PS\1\3\0\0\0\1", 8),
               Kind::reliable};
  check(!transfer(close, true) && !transfer(close, true));
  check(!transfer(first, false) && receiver.state() == State::closed);
}

void lifecycle() {
  Client client;
  SessionReceiver receiver;
  check(client.send("x") == Admission::invalid);
  client.connect(receiver.port());
  check(client.state() == State::opening && !client.close());
  auto stop = Clock::now() + 2s;
  while (client.state() == State::opening && Clock::now() < stop) {
    receiver.poll();
    client.poll();
  }
  check(client.state() == State::open);
  check(client.send("") == Admission::invalid);
  std::string large(fragment_payload * max_fragments, 'a');
  check(client.send(large + "x") == Admission::invalid);
  check(client.send(large, {.replace = true}) == Admission::invalid);
  check(client.send(large) == Admission::accepted);
  check(client.send("old", {.stream = 4, .replace = true}) ==
        Admission::accepted);
  check(client.send(large) == Admission::full);
  check(client.send("new", {.stream = 4, .replace = true}) ==
        Admission::replaced);
  check(!client.close());
  check(client.queue_stats().replaced == 1);
  // There is still room for 63 fragments after rejecting a 64-fragment batch.
  check(client.send(std::string(fragment_payload * 63, 'b')) ==
        Admission::accepted);
}

void fair_queue() {
  Queue q;
  Time t{};
  for (unsigned i = 0; i < 12; ++i) {
    Message msg{{i, "x"}, t + 1s, uint8_t(1 + i % 2)};
    msg.stream = i % 2;
    check(q.push(msg, t));
  }
  int high = 0;
  for (int i = 0; i < 9; ++i)
    high += q.take(Policy::wfq, t, 8000).value().stream == 1;
  check(high == 6);
  q.expire(t + 1s);
  check(q.size() == 0);
  Message large{{12, std::string(200, 'x')}, t + 2s, 2};
  large.stream = 1;
  check(q.push(large, t + 1s));
  check(q.push({{13, "a"}, t + 2s, 1}, t + 1s));
  check(q.take(Policy::wfq, t + 1s, 8000).value().packet.id == 13);
}

void streams() {
  Time t{};
  Queue q;
  Message first{{1, "A"}, t + 1s, 5, 42}, second{{2, "B"}, t + 1s, 1, 42};
  second.stream = 2;
  second.utility = 100;
  check(q.push(first, t) && q.push(second, t) && q.size() == 2);
  check(q.take(Policy::adaptive, t, 8000).value().packet.id == 2);
  Window w(1, 200ms);
  check(w.dispatch(q, t + 10ms, [](const Packet &) {}));
  check(w.mean_queue_ms == 10);
}

void timely() {
  Time t{};
  Window w(2, 200ms, RetryPolicy::estimated_arrival);
  w.track({{1, "a", Kind::reliable}, t + 1s, 1}, t);
  w.acknowledge({1, "", Kind::ack}, t + 100ms);
  w.track({{2, "b", Kind::reliable}, t + 415ms, 1}, t + 100ms);
  w.service(t + 400ms, [](const Packet &) { check(false); });
  check(w.suppressed == 1 && w.retried == 0 && !w.control().inflight());
  w.acknowledge({2, "", Kind::ack}, t + 410ms);
  check(w.acked == 2 && w.empty() && w.monitor().samples() == 1);
}
} // namespace
int main(int argc, char **argv) try {
  check(argc == 2);
  std::string_view name = argv[1];
  if (name == "reassembly")
    reassembly();
  else if (name == "lifecycle")
    lifecycle();
  else if (name == "fair_queue")
    fair_queue();
  else if (name == "streams")
    streams();
  else if (name == "timely")
    timely();
  else
    return 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

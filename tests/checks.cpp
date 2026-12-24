#include "pulseroute/pulse.hpp"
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
  if (name == "codec") {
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

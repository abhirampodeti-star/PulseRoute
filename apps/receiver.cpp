#include "args.hpp"
#include "pulseroute/reactor.hpp"
#include <iostream>
#include <set>
using namespace pulse;
int main(int argc, char **argv) try {
  if (argc > 5)
    throw std::invalid_argument(
        "receiver [port [count [timeout_ms [linger_ms]]]]");
  int port = argc > 1 ? number(argv[1], 0, 65535) : 9000;
  int count = argc > 2 ? number(argv[2], 1, 100000) : 3;
  int timeout = argc > 3 ? number(argv[3], 1, 3600000) : 60000;
  int linger = argc > 4 ? number(argv[4], 0, 60000) : 1600;
  Endpoint socket(port);
  Reactor loop(&socket);
  loop.arm(std::chrono::milliseconds(timeout));
  std::cout << "READY " << socket.port() << std::endl;
  int received = 0, dropped = 0;
  std::set<std::pair<uint16_t, uint32_t>> seen;
  int duplicates = 0;
  while (true) {
    if (received == count && !linger)
      break;
    if (loop.wait() == Reactor::Event::timeout) {
      if (received == count)
        break;
      std::cerr << "TIMEOUT received=" << received << " malformed=" << dropped
                << '\n';
      return 2;
    }
    // Limit each batch so traffic cannot starve the timer.
    for (int i = 0; i < 32; i++) {
      try {
        uint16_t source;
        auto p = socket.try_receive(&source);
        if (!p)
          break;
        if (p->kind == Kind::ack)
          continue;
        if (p->kind == Kind::reliable) {
          bool duplicate = seen.contains({source, p->id});
          if (!duplicate && received == count)
            continue;
          socket.send(source, {p->id, "", Kind::ack});
          if (duplicate) {
            ++duplicates;
            continue;
          }
          seen.emplace(source, p->id);
        }
        if (received == count)
          continue;
        std::cout << "RX " << p->id << " ";
        for (unsigned char c : p->data)
          std::cout << char(c >= 32 && c <= 126 ? c : '?');
        std::cout << std::endl;
        if (++received == count) {
          if (linger)
            loop.arm(std::chrono::milliseconds(linger));
          break;
        }
      } catch (const std::invalid_argument &) {
        ++dropped;
      }
    }
  }
  std::cout << "DONE received=" << received << " malformed=" << dropped
            << " duplicates=" << duplicates << '\n';
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

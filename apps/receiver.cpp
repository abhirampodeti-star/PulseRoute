#include "args.hpp"
#include "pulseroute/reactor.hpp"
#include <iostream>
using namespace pulse;
int main(int argc, char **argv) try {
  if (argc > 4)
    throw std::invalid_argument("receiver [port [count [timeout_ms]]]");
  int port = argc > 1 ? number(argv[1], 0, 65535) : 9000;
  int count = argc > 2 ? number(argv[2], 1, 100000) : 3;
  int timeout = argc > 3 ? number(argv[3], 1, 3600000) : 60000;
  Endpoint socket(port);
  Reactor loop(&socket);
  loop.arm(std::chrono::milliseconds(timeout));
  std::cout << "READY " << socket.port() << std::endl;
  int received = 0, dropped = 0;
  while (received < count) {
    if (loop.wait() == Reactor::Event::timeout) {
      std::cerr << "TIMEOUT received=" << received << " malformed=" << dropped
                << '\n';
      return 2;
    }
    // Limit each batch so traffic cannot starve the timer.
    for (int i = 0; i < 32 && received < count; i++) {
      try {
        auto p = socket.try_receive();
        if (!p)
          break;
        std::cout << "RX " << p->id << " ";
        for (unsigned char c : p->data)
          std::cout << char(c >= 32 && c <= 126 ? c : '?');
        std::cout << std::endl;
        ++received;
      } catch (const std::invalid_argument &) {
        ++dropped;
      }
    }
  }
  std::cout << "DONE received=" << received << " malformed=" << dropped << '\n';
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

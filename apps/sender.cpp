#include "args.hpp"
#include "pulseroute/reactor.hpp"
#include <iostream>
using namespace pulse;
int main(int argc, char **argv) try {
  if (argc > 3)
    throw std::invalid_argument("sender [port [interval_ms]]");
  int port = argc > 1 ? number(argv[1], 1, 65535) : 9000;
  auto interval =
      std::chrono::milliseconds(argc > 2 ? number(argv[2], 1, 1000) : 100);
  Endpoint socket;
  Reactor loop;
  Queue q;
  auto start = Clock::now();
  q.push({{1, "diagnostics"}, start + 30s, 1}, start);
  q.push({{2, "gps-old"}, start + 10s, 4, 42}, start);
  q.push({{3, "gps-new"}, start + 10s, 4, 42}, start);
  q.push({{4, "brake"}, start + 5s, 10}, start);
  int sent = 0;
  for (int i = 0; i < 3; ++i) {
    if (i) {
      loop.arm(interval);
      loop.wait();
    }
    auto m = q.take(Policy::adaptive, Clock::now(), 80000);
    if (!m)
      break;
    socket.send(port, m->packet);
    std::cout << "TX " << m->packet.id << " " << m->packet.data << std::endl;
    ++sent;
  }
  std::cout << "DONE sent=" << sent << " replaced=" << q.stats().replaced
            << " expired=" << q.stats().expired << '\n';
  return sent == 3 ? 0 : 2;
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

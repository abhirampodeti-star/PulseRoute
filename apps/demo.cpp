#include "pulseroute/pulse.hpp"
#include <iostream>
#include <thread>
using namespace pulse;
int main() try {
  Endpoint sender, receiver;
  auto port = receiver.port();
  constexpr uint32_t rate = 80000;
  std::cout << "policy,received_ids,on_time,expired,replaced,on_time_utility\n";
  for (auto [name, policy] : {std::pair{"FIFO", Policy::fifo},
                              {"Priority", Policy::priority},
                              {"EDF", Policy::edf},
                              {"Adaptive", Policy::adaptive}}) {
    Queue q;
    auto start = Clock::now();
    q.push({{1, std::string(1000, 'L')}, start + 1s, 2}, start);
    q.push({{2, "gps-old"}, start + 300ms, 3, 42}, start);
    q.push({{3, "gps-new"}, start + 300ms, 3, 42}, start);
    q.push({{4, "brake"}, start + 50ms, 10}, start);
    q.push({{5, std::string(800, 'S')}, start + 35ms, 5}, start);
    int utility = 0, on_time = 0;
    std::cout << name << ",";
    while (auto m = q.take(policy, Clock::now(), rate)) {
      // Emulate a serial link before handing each datagram to loopback.
      std::this_thread::sleep_for(std::chrono::duration<double>(
          8.0 * (12 + m->packet.data.size()) / rate));
      sender.send(port, m->packet);
      auto received = receiver.receive(500ms);
      if (!received || *received != m->packet)
        throw std::runtime_error("delivery mismatch");
      if (Clock::now() <= m->deadline) {
        utility += m->priority;
        ++on_time;
      }
      std::cout << received->id << " ";
    }
    auto stats = q.stats();
    std::cout << "," << on_time << "," << stats.expired << "," << stats.replaced
              << "," << utility << "\n";
  }
} catch (const std::exception &e) {
  std::cerr << e.what() << "\n";
  return 1;
}

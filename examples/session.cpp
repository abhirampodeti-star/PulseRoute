#include <iostream>
#include <pulseroute/session.hpp>
#include <thread>

int main() {
  using namespace std::chrono_literals;
  pulse::SessionReceiver receiver;
  pulse::Client client;
  client.connect(receiver.port());
  const auto stop = pulse::Clock::now() + 5s;
  const std::string payload(4096, 'x');
  bool submitted = false, received = false;
  while (pulse::Clock::now() < stop) {
    client.poll();
    if (auto message = receiver.poll()) {
      if (received || message->stream != 7 || message->payload != payload)
        return 1;
      received = true;
      std::cout << "Received " << message->payload.size() << " bytes on stream "
                << message->stream << '\n';
    }
    if (client.state() == pulse::State::open) {
      if (!submitted) {
        auto status =
            client.send(payload, {.stream = 7, .priority = 20, .lifetime = 2s});
        if (status != pulse::Admission::accepted)
          return 1;
        submitted = true;
      } else if (client.drained()) {
        client.close();
      }
    }
    if (client.state() == pulse::State::closed)
      return received && receiver.state() == pulse::State::closed ? 0 : 1;
    std::this_thread::sleep_for(1ms);
  }
  return 1;
}

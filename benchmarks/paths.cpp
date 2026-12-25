#include "../apps/args.hpp"
#include "pulseroute/multipath.hpp"
#include "workload.hpp"
#include <iomanip>
#include <iostream>
using namespace bench;

namespace {
void field(std::string key, auto value) {
  std::cout << key << "=" << value << "\n";
}
struct Counters {
  size_t packets = 0, bytes = 0, probes = 0, retries = 0, replica_bytes = 0;
};
void run(Routing mode, unsigned seed, unsigned duration, bool alerts,
         std::array<Link, 2> &links) {
  Time stop = Time{} + std::chrono::milliseconds(duration);
  Time end = stop + 1s;
  auto trace = generate(seed, stop);
  if (alerts)
    std::erase_if(trace, [](auto &rec) { return rec.stream != 0; });
  Multipath tx(mode);
  PathReceiver rx;
  size_t cursor = 0, duplicates = 0;
  std::array<Counters, 2> counts{};
  while (links[0].now <= end) {
    auto now = links[0].now;
    for (size_t i = 0; i < 2; i++) {
      auto &link = links[i];
      while (auto data = link.receive(false)) {
        auto &pkt = data->packet;
        auto result = rx.accept(pkt);
        if (result.deliver)
          trace.at(pkt.id - 1).arrived = now;
        else if (!(pkt.id & probe_bit))
          ++duplicates;
        if (result.ack)
          link.send(*result.ack, data->attempt);
      }
      while (auto ack = link.receive(true))
        tx.acknowledge(i, ack->packet, now);
    }
    if (now == end)
      break;
    while (cursor < trace.size() && trace[cursor].created <= now) {
      tx.submit(make_message(trace[cursor], uint32_t(cursor + 1)), now);
      ++cursor;
    }
    for (auto &sent : tx.poll(now)) {
      auto &c = counts[sent.path];
      auto size = sent.packet.data.size() + 12;
      c.bytes += size;
      if (sent.reason == Reason::probe)
        ++c.probes;
      else
        ++c.packets;
      if (sent.reason == Reason::retry)
        ++c.retries;
      if (sent.reason == Reason::replica)
        c.replica_bytes += size;
      links[sent.path].send(sent.packet, sent.attempt);
    }
    auto wake = std::min(end, tx.wake(now));
    if (cursor < trace.size())
      wake = std::min(wake, trace[cursor].created);
    links[0].advance(wake, &links[1]);
  }
  size_t earned = 0, offered = 0, timely = 0, delivered = 0, critical = 0,
         hits = 0, useful = 0;
  for (auto &rec : trace) {
    auto &s = streams[rec.stream];
    offered += s.utility;
    if (rec.stream == 0)
      ++critical;
    if (!rec.arrived)
      continue;
    ++delivered;
    if (*rec.arrived <= rec.deadline()) {
      earned += s.utility;
      ++timely;
      useful += s.bytes;
      if (rec.stream == 0)
        ++hits;
    }
  }
  field("generated", trace.size());
  field("delivered", delivered);
  field("on_time", timely);
  field("dsr", double(timely) / trace.size());
  field("udr", double(earned) / offered);
  field("brake_dsr", double(hits) / critical);
  field("useful_goodput_bps", useful * 8000.0 / (duration + 1000));
  field("duplicates", duplicates);
  field("replicas", tx.stats().replicas);
  field("replica_bytes", counts[0].replica_bytes + counts[1].replica_bytes);
  field("forward_bytes", counts[0].bytes + counts[1].bytes);
  field("rerouted", tx.stats().rerouted);
  field("confirmed", tx.stats().confirmed);
  field("rejected", tx.queue().stats().rejected);
  field("replaced", tx.queue().stats().replaced);
  for (size_t i = 0; i < 2; i++) {
    auto &route = tx.route(i);
    auto &net = route.window.monitor();
    std::string prefix = i ? "b_" : "a_";
    field(prefix + "transmissions", counts[i].packets);
    field(prefix + "retries", counts[i].retries);
    field(prefix + "probes", counts[i].probes);
    field(prefix + "samples", net.samples());
    if (net.samples())
      field(prefix + "srtt_ms", net.srtt_ms());
    else
      field(prefix + "srtt_ms", "");
    field(prefix + "timeout_ratio", net.timeout_ratio());
    field(prefix + "cwnd", route.window.control().cwnd());
    field(prefix + "failures", route.failures);
    field(prefix + "recoveries", route.recoveries);
  }
}
} // namespace
int main(int argc, char **argv) try {
  if (argc < 6)
    throw std::invalid_argument("use benchmarks/paths.py");
  auto mode = static_cast<Routing>(number(argv[1], 0, 3));
  unsigned seed = number(argv[2], 0, 2147483647);
  unsigned duration = number(argv[3], 100, 60000);
  bool alerts = number(argv[4], 0, 1);
  int pos = 5;
  auto read = [&](int min, int max) {
    if (pos >= argc)
      throw std::invalid_argument("missing link parameters");
    return number(argv[pos++], min, max);
  };
  auto path = [&](unsigned salt) {
    int phases = read(0, 16);
    std::vector<Profile> profiles;
    int tx = -1, rx = -1;
    if (!phases) {
      tx = read(0, 1000000);
      rx = read(0, 1000000);
    }
    for (int i = 0; i < phases; ++i) {
      unsigned kbps = read(1, 1000000), delay = read(0, 10000000);
      unsigned jitter = read(0, delay), loss = read(0, 1000000);
      profiles.push_back({kbps, delay, jitter, loss});
    }
    return Link(std::move(profiles), seed ^ salt,
                std::chrono::milliseconds(duration), tx, rx);
  };
  std::array<Link, 2> links{path(0), path(0x80000000u)};
  if (pos != argc)
    throw std::invalid_argument("extra parameters");
  std::cout << std::fixed << std::setprecision(6);
  run(mode, seed, duration, alerts, links);
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

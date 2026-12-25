#include "../apps/args.hpp"
#include "link.hpp"
#include "pulseroute/reliability.hpp"
#include <algorithm>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <random>
using namespace bench;
namespace {
struct Stream {
  const char *name;
  unsigned period_ms, bytes, deadline_ms;
  uint8_t utility;
  Kind kind;
};
constexpr std::array streams{
    Stream{"brake", 100, 128, 20, 100, Kind::reliable},
    Stream{"obstacle", 25, 512, 50, 40, Kind::reliable},
    Stream{"gps", 20, 256, 100, 15, Kind::data},
    Stream{"sensor", 10, 1024, 500, 5, Kind::data},
    Stream{"camera_chunk", 4, 1100, 200, 3, Kind::data},
    Stream{"log_chunk", 50, 1000, 1000, 1, Kind::reliable}};
struct Record {
  size_t stream;
  Time created;
  unsigned attempts = 0;
  std::optional<Time> arrived{};
  auto deadline() const {
    return created + std::chrono::milliseconds(streams[stream].deadline_ms);
  }
};
std::vector<Record> generate(unsigned seed, Time end) {
  std::vector<Record> trace;
  std::mt19937 rng(seed);
  for (size_t i = 0; i < streams.size(); ++i) {
    auto period = streams[i].period_ms;
    for (auto at = Time{} + std::chrono::milliseconds(rng() % period); at < end;
         at += std::chrono::milliseconds(period))
      trace.push_back({i, at});
  }
  std::stable_sort(trace.begin(), trace.end(),
                   [](auto &a, auto &b) { return a.created < b.created; });
  return trace;
}

double ms(Clock::duration duration) {
  return std::chrono::duration<double, std::milli>(duration).count();
}
void metric(std::string name, auto value) {
  std::cout << name << '=' << value << '\n';
}

struct Metrics {
  size_t bytes = 0, retry_bytes = 0, duplicates = 0, queue_peak = 0;
  double queue_area = 0, decision_ns = 0;
  unsigned decisions = 0;
  void report(const std::vector<Record> &trace, Time end, const Queue &q,
              const Window &w) {
    size_t delivered = 0, timely = 0, utility = 0, earned = 0, useful = 0;
    std::array<unsigned, streams.size()> generated{}, hits{};
    std::vector<double> latency;
    for (auto &r : trace) {
      auto &s = streams[r.stream];
      utility += s.utility;
      ++generated[r.stream];
      if (!r.arrived)
        continue;
      ++delivered;
      latency.push_back(ms(*r.arrived - r.created));
      if (*r.arrived <= r.deadline()) {
        ++timely;
        ++hits[r.stream];
        useful += s.bytes;
        earned += s.utility;
      }
    }
    double sum = 0, squared = 0;
    for (size_t i = 0; i < streams.size(); ++i) {
      auto ratio = double(hits[i]) / generated[i];
      metric(std::string(streams[i].name) + "_dsr", ratio);
      sum += ratio;
      squared += ratio * ratio;
    }
    metric("jain_dsr", squared ? sum * sum / (streams.size() * squared) : 0);
    metric("generated", trace.size());
    metric("delivered", delivered);
    metric("on_time", timely);
    metric("dsr", double(timely) / trace.size());
    metric("earned_utility", earned);
    metric("offered_utility", utility);
    metric("udr", double(earned) / utility);
    metric("useful_bytes", useful);
    metric("useful_goodput_bps", useful * 8000.0 / ms(end - Time{}));
    metric("first_sends", decisions);
    metric("acked", w.acked);
    metric("rtt_samples", w.monitor().samples());
    metric("peak_flight_bytes", w.control().peak());
    metric("tx_bytes", bytes);
    metric("retry_bytes", retry_bytes);
    metric("retry_ratio", bytes ? double(retry_bytes) / bytes : 0);
    metric("retries", w.retried);
    metric("duplicates", duplicates);
    metric("ack_expired", w.expired);
    metric("retry_exhausted", w.exhausted);
    metric("queue_expired", q.stats().expired);
    metric("queue_expiry_ratio", double(q.stats().expired) / trace.size());
    metric("replaced", q.stats().replaced);
    metric("rejected", q.stats().rejected);
    metric("queue_peak", queue_peak);
    metric("queue_mean", queue_area / ms(end - Time{}));
    std::sort(latency.begin(), latency.end());
    if (latency.empty()) {
      for (auto name : {"avg_ms", "p50_ms", "p95_ms", "p99_ms"})
        metric(name, "");
    } else {
      metric("avg_ms", std::accumulate(latency.begin(), latency.end(), 0.0) /
                           latency.size());
      for (int p : {50, 95, 99})
        metric("p" + std::to_string(p) + "_ms",
               latency[(p * latency.size() + 99) / 100 - 1]);
    }
    metric("dispatch_ns", decisions ? decision_ns / decisions : 0);
  }
};
void run(Policy policy, unsigned seed, unsigned duration_ms,
         std::vector<Profile> profiles, int tx, int rx) {
  const Time stop = Time{} + std::chrono::milliseconds(duration_ms);
  const Time end = stop + 1s;
  auto trace = generate(seed, stop);
  Window w(3, 200ms);
  Queue q(128);
  Metrics stats;
  size_t next = 0;
  bool sim = !profiles.empty();
  Link link(std::move(profiles), seed, stop - Time{}, tx, rx);
  while (link.now <= end) {
    auto now = link.now;
    // Arrival at a deadline counts. ACKs at the timeout win the tie.
    while (auto frame = link.receive(false)) {
      auto &p = frame->packet;
      auto &r = trace.at(p.id - 1);
      if (!r.arrived)
        r.arrived = now;
      else
        ++stats.duplicates;
      if (p.kind == Kind::reliable)
        link.send({p.id, "", Kind::ack}, frame->attempt);
    }
    while (auto ack = link.receive(true))
      w.acknowledge(ack->packet, now);
    if (now == end)
      break;
    q.expire(now);
    while (next < trace.size() && trace[next].created <= now) {
      auto &r = trace[next++];
      auto &s = streams[r.stream];
      Message m{{uint32_t(next), std::string(s.bytes, 'x'), s.kind},
                r.deadline(),
                s.utility};
      if (std::string_view(s.name) == "gps")
        m.replacement_key = 1;
      q.try_push(m, now);
    }
    stats.queue_peak = std::max(stats.queue_peak, q.size());
    auto transmit = [&](const Packet &p) {
      auto &r = trace.at(p.id - 1);
      auto size = p.data.size() + 12;
      stats.bytes += size;
      if (r.attempts)
        stats.retry_bytes += size;
      link.send(p, r.attempts++);
    };
    w.service(now, transmit);
    auto before = Clock::now();
    w.dispatch(
        q, now,
        [&](const Packet &p) {
          stats.decision_ns +=
              std::chrono::duration<double, std::nano>(Clock::now() - before)
                  .count();
          ++stats.decisions;
          transmit(p);
        },
        policy);
    auto wake = std::min(end, w.wake(q, now));
    if (next < trace.size())
      wake = std::min(wake, trace[next].created);
    link.advance(wake);
    stats.queue_area += q.size() * ms(std::min(link.now, end) - now);
  }
  q.expire(end);
  metric("sim_drops", sim ? std::to_string(link.drops) : "");
  stats.report(trace, end, q, w);
}
} // namespace
int main(int argc, char **argv) try {
  auto cpu = std::clock();
  auto start = Clock::now();
  if (argc < 6)
    throw std::invalid_argument("use benchmarks/run.py");
  auto policy = static_cast<Policy>(number(argv[1], 0, 3));
  unsigned seed = number(argv[2], 0, 2147483647);
  unsigned duration = number(argv[3], 100, 60000);
  int tx = -1, rx = -1;
  std::vector<Profile> profiles;
  if (std::string_view(argv[4]) == "udp" && argc == 7) {
    tx = number(argv[5], 0, 1000000);
    rx = number(argv[6], 0, 1000000);
  } else {
    if ((argc - 4) % 4)
      throw std::invalid_argument("incomplete link profile");
    for (int i = 4; i < argc; i += 4) {
      int kbps = number(argv[i], 1, 1000000);
      int delay = number(argv[i + 1], 0, 10000000);
      int jitter = number(argv[i + 2], 0, delay);
      int loss = number(argv[i + 3], 0, 1000000);
      profiles.push_back(
          {unsigned(kbps), unsigned(delay), unsigned(jitter), unsigned(loss)});
    }
  }
  std::cout << std::fixed << std::setprecision(6);
  run(policy, seed, duration, std::move(profiles), tx, rx);
  double cpu_ms = 1000.0 * (std::clock() - cpu) / CLOCKS_PER_SEC;
  metric("cpu_ms", cpu_ms);
  metric("cpu_pct", 100 * cpu_ms / ms(Clock::now() - start));
  std::ifstream status("/proc/self/status");
  std::string field;
  while (status >> field) {
    if (field == "VmHWM:") {
      size_t kb;
      if (status >> kb)
        metric("peak_rss_kib", kb);
      break;
    }
    std::getline(status, field);
  }
} catch (const std::exception &e) {
  std::cerr << e.what() << '\n';
  return 1;
}

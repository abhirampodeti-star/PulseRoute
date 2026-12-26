#pragma once
#include "link.hpp"
#include <algorithm>
#include <random>
namespace bench {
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
inline std::vector<Record> generate(unsigned seed, Time end) {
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

inline Message make_message(const Record &r, uint32_t id) {
  auto &s = streams[r.stream];
  Message m{{id, std::string(s.bytes, 'x'), s.kind}, r.deadline(), s.utility};
  m.stream = static_cast<uint32_t>(r.stream);
  if (std::string_view(s.name) == "gps")
    m.replacement_key = 1;
  return m;
}
} // namespace bench

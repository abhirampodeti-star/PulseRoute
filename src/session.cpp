#include "pulseroute/session.hpp"
#include <random>

namespace pulse {
namespace {
enum class Op : uint8_t { open = 1, data, close };
std::string frame(Op op, uint32_t session, uint32_t stream = 0,
                  uint32_t first = 0, size_t index = 0, size_t count = 0) {
  std::string out = "PS\1";
  out.push_back(static_cast<char>(op));
  auto put = [&](uint32_t n, int bytes) {
    while (bytes)
      out.push_back(static_cast<char>((n >> (8 * --bytes)) & 255));
  };
  put(session, 4);
  if (op == Op::data) {
    put(stream, 4);
    put(first, 4);
    put(index, 2);
    put(count, 2);
  }
  return out;
}
uint32_t read(std::string_view data, size_t at, size_t length) {
  uint32_t value = 0;
  for (unsigned char byte : data.substr(at, length))
    value = (value << 8) | byte;
  return value;
}
} // namespace

void Client::control(State state) {
  const bool opening = state == State::opening;
  auto now = Clock::now();
  uint32_t id = opening ? session_ : session_ + session_frames + 1;
  Packet packet{id, frame(opening ? Op::open : Op::close, session_),
                Kind::reliable};
  window_.track({packet, now + 5s, 1}, now);
  state_ = state;
  control_acks_ = window_.acked;
  socket_.send(port_, packet);
}

void Client::connect(uint16_t port) {
  if (!port || state_ != State::idle)
    throw std::invalid_argument(
        "expected an unused client and a valid loopback port");
  port_ = port;
  session_ = std::random_device{}() & 0x7fffe000u;
  next_ = session_ + 1;
  control(State::opening);
}

Admission Client::send(std::string_view data, MessageOptions o) {
  if (state_ != State::open || data.empty() ||
      data.size() > fragment_payload * max_fragments || !o.priority ||
      o.lifetime <= 0ms || o.lifetime > 1h || !std::isfinite(o.utility) ||
      o.utility < 0)
    return Admission::invalid;
  size_t count = (data.size() + fragment_payload - 1) / fragment_payload;
  if ((o.replace && count > 1) || next_ - session_ + count > session_frames + 1)
    return Admission::invalid;
  auto now = Clock::now();
  queue_.expire(now);
  if (!o.replace && count > queue_.available())
    return Admission::full;
  const auto first = next_;
  Admission result = Admission::accepted;
  for (size_t i = 0; i < count; ++i) {
    auto body = frame(Op::data, session_, o.stream, first, i, count);
    body.append(data.substr(i * fragment_payload, fragment_payload));
    Message m{
        {next_, std::move(body), o.reliable ? Kind::reliable : Kind::data},
        now + o.lifetime,
        o.priority};
    m.stream = o.stream;
    m.utility = o.utility;
    if (o.replace)
      m.replacement_key = o.stream;
    result = queue_.try_push(m, now);
    if (result == Admission::full || result == Admission::invalid)
      return result;
    ++next_;
  }
  return result;
}

bool Client::drained() const {
  return !queue_.size() && window_.empty() && window_.control().inflight() == 0;
}

bool Client::close() {
  if (state_ != State::open || !drained() ||
      window_.control().ready() > Clock::now())
    return false;
  control(State::closing);
  return true;
}

void Client::poll() {
  if (state_ == State::idle || state_ == State::failed ||
      state_ == State::closed)
    return;
  for (int i = 0; i < 32; ++i) {
    uint16_t source;
    try {
      auto p = socket_.try_receive(&source);
      if (!p)
        break;
      if (source == port_)
        window_.acknowledge(*p, Clock::now());
    } catch (const std::invalid_argument &) {
      continue;
    }
  }
  auto send = [&](const Packet &p) { socket_.send(port_, p); };
  auto now = Clock::now();
  window_.service(now, send);
  if (state_ == State::open)
    window_.dispatch(queue_, now, send, policy_);
  else if (window_.empty()) {
    if (window_.acked == control_acks_)
      state_ = State::failed;
    else
      state_ = state_ == State::opening ? State::open : State::closed;
  }
}

std::optional<Delivery> SessionReceiver::poll() {
  for (int i = 0; i < 32; ++i) {
    uint16_t source;
    try {
      auto p = socket_.try_receive(&source);
      if (!p)
        break;
      if (auto result = accept(*p, source))
        return result;
    } catch (const std::invalid_argument &) {
      continue;
    }
  }
  return {};
}

std::optional<Delivery> SessionReceiver::accept(const Packet &p,
                                                uint16_t source) {
  std::string_view data = p.data;
  if (data.size() < 8 || !data.starts_with("PS\1"))
    return {};
  auto op = static_cast<Op>(data[3]);
  auto session = read(data, 4, 4);
  if (session > 0x7fffe000u)
    return {};
  auto ack = [&] {
    if (p.kind == Kind::reliable)
      socket_.send(source, {p.id, "", Kind::ack});
  };
  if (op == Op::open && data.size() == 8 && p.kind == Kind::reliable &&
      p.id == session) {
    if (state_ == State::idle) {
      peer_ = source;
      session_ = session;
      state_ = State::open;
    }
    if (source == peer_ && session == session_ && state_ == State::open)
      ack();
    return {};
  }
  if (source != peer_ || session != session_ || state_ == State::idle)
    return {};
  if (op == Op::close && data.size() == 8 && p.kind == Kind::reliable &&
      p.id == session + session_frames + 1) {
    state_ = State::closed;
    messages_.clear();
    ack();
    return {};
  }
  if (state_ != State::open || op != Op::data || data.size() <= 20)
    return {};
  auto stream = read(data, 8, 4), first = read(data, 12, 4);
  auto index = read(data, 16, 2), count = read(data, 18, 2);
  data.remove_prefix(20);
  if (count > max_fragments || index >= count || first <= session ||
      first > session + session_frames + 1 - count || first + index != p.id ||
      (index + 1 < count && data.size() != fragment_payload))
    return {};

  // A logical message owns a disjoint range of packet IDs. Keep completed
  // ranges until close so delayed retries get ACKs without redelivery.
  auto it = messages_.lower_bound(first);
  if (it == messages_.end() || it->first != first) {
    if (it != messages_.end() && first + count > it->first)
      return {};
    if (it != messages_.begin()) {
      auto prev = std::prev(it);
      if (prev->first + prev->second.count > first)
        return {};
    }
    it = messages_.emplace_hint(
        it, first,
        Assembly{stream, p.kind, count, 0, std::vector<std::string>(count)});
  }
  auto &a = it->second;
  if (a.stream != stream || a.count != count || a.kind != p.kind)
    return {};
  if (a.received == count || !a.parts[index].empty()) {
    ack();
    return {};
  }
  a.parts[index] = data;
  ++a.received;
  ack();
  if (a.received != count)
    return {};
  Delivery result{stream, {}};
  for (auto &part : a.parts)
    result.payload += part;
  a.parts.clear();
  return result;
}
} // namespace pulse

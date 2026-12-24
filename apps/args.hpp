#pragma once
#include <charconv>
#include <stdexcept>
#include <string_view>
inline int number(std::string_view text, int low, int high) {
  int n;
  auto end = text.data() + text.size();
  auto [ptr, error] = std::from_chars(text.data(), end, n);
  if (error != std::errc{} || ptr != end || n < low || n > high)
    throw std::invalid_argument("invalid numeric argument");
  return n;
}

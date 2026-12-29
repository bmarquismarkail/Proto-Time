#pragma once
#include <array>
#include <bit>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <type_traits>
#include <vector>

namespace NES {
// State fields are explicitly enumerated by visit(), never raw object layouts.
class Encoder {
  template <class T> void field(T &value) {
    if constexpr (std::is_integral_v<T>) {
      auto bits = static_cast<uint64_t>(value);
      for (size_t i = 0; i < sizeof(T); ++i) {
        bytes.push_back(uint8_t(bits));
        bits >>= 8;
      }
    } else
      value.visit(*this);
  }
  // The ROM header determines RAM sizes. Never allocate from checkpoint data.
  void field(std::vector<uint8_t> &ram) {
    for (auto &byte : ram)
      field(byte);
  }
  template <class T, size_t N> void field(std::array<T, N> &values) {
    for (auto &x : values)
      field(x);
  }

public:
  std::vector<uint8_t> bytes;
  template <class... T> void operator()(T &...fields) { (field(fields), ...); }
};
class Decoder {
  std::span<const uint8_t> bytes;
  template <class T> void field(T &value) {
    if constexpr (std::is_integral_v<T>) {
      if (bytes.size() < sizeof(T))
        throw std::invalid_argument("Truncated NES state");
      uint64_t bits = 0;
      for (size_t i = 0; i < sizeof(T); ++i)
        bits |= uint64_t(bytes[i]) << (8 * i);
      bytes = bytes.subspan(sizeof(T));
      if constexpr (std::is_same_v<T, bool>) {
        if (bits > 1)
          throw std::invalid_argument("Invalid NES flag");
        value = bits != 0;
      } else
        value = std::bit_cast<T>(static_cast<std::make_unsigned_t<T>>(bits));
    } else
      value.visit(*this);
  }
  // The ROM header determines RAM sizes. Never allocate from checkpoint data.
  void field(std::vector<uint8_t> &ram) {
    for (auto &byte : ram)
      field(byte);
  }
  template <class T, size_t N> void field(std::array<T, N> &values) {
    for (auto &x : values)
      field(x);
  }

public:
  explicit Decoder(std::span<const uint8_t> data) : bytes(data) {}
  template <class... T> void operator()(T &...fields) { (field(fields), ...); }
  void finish() const {
    if (!bytes.empty())
      throw std::invalid_argument("Trailing NES state");
  }
};
} // namespace NES

// Minimal Diehl IZAR/SAP PRIOS decoder for ESPHome.
// Adapted from wmbusmeters driver_izar.cc and manufacturer_specificities.cc.
// Original project: https://github.com/wmbusmeters/wmbusmeters
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace izar {
struct Reading {
  uint32_t total_litres = 0;
  uint32_t last_month_litres = 0;
  float battery_years = 0;
  uint32_t meter_id = 0;
};

inline uint32_t be32(const uint8_t *p) {
  return (uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) |
         (uint32_t(p[2]) << 8) | uint32_t(p[3]);
}
inline uint32_t le32(const uint8_t *p) {
  return uint32_t(p[0]) | (uint32_t(p[1]) << 8) |
         (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}

inline bool decode(const uint8_t *p, size_t len, Reading &out) {
  // SAP manufacturer 0x4c30 (little-endian in WMBus), SND_NR, CI A0-A7.
  if (!p || len < 26 || p[0] != len - 1 || p[1] != 0x44 ||
      p[2] != 0x30 || p[3] != 0x4c || p[10] < 0xa0 || p[10] > 0xa7)
    return false;

  // Both known manufacturer default keys, collapsed from 8 bytes to 32 bits.
  static constexpr uint8_t keys[2][8] = {
      {0x39, 0xbc, 0x8a, 0x10, 0xe6, 0x6d, 0x83, 0xf8},
      {0x51, 0x72, 0x89, 0x10, 0xe6, 0x6d, 0x83, 0xf8}};
  for (const auto &kb : keys) {
    uint32_t state = be32(kb) ^ be32(kb + 4) ^ be32(p + 2) ^
                     be32(p + 6) ^ be32(p + 10);
    uint8_t decoded[11] = {};
    for (size_t i = 0; i < 11; ++i) {
      for (int j = 0; j < 8; ++j) {
        uint32_t bit = ((state >> 1) ^ (state >> 2) ^
                        (state >> 11) ^ (state >> 31)) & 1U;
        state = (state << 1) | bit;
      }
      decoded[i] = p[15 + i] ^ uint8_t(state);
    }
    if (decoded[0] != 0x4b)
      continue;
    Reading r;
    r.meter_id = le32(p + 4);
    r.total_litres = le32(decoded + 1);
    r.last_month_litres = le32(decoded + 5);
    r.battery_years = float(p[12] & 0x1f) / 2.0f;
    out = r;
    return true;
  }
  return false;
}
inline bool decode(const std::vector<uint8_t> &bytes, Reading &out) {
  return decode(bytes.data(), bytes.size(), out);
}
} // namespace izar

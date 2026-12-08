#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#ifdef ESP_PLATFORM
#include "bootloader_random.h"
#include "esp_random.h"
#endif

namespace water {

inline constexpr char SETUP_IP[] = "192.168.4.1";
inline constexpr char SETUP_URL[] = "http://192.168.4.1/water/network";
inline constexpr char SETUP_ALPHABET[] = "23456789ABCDEFGHJKLMNPQRSTUVWXYZ";

#ifdef ESP_PLATFORM
// Call only during early startup, before Wi-Fi, RF and ADC initialization.
inline std::array<uint32_t, 3> setup_randomness() {
  std::array<uint32_t, 3> values{};
  bootloader_random_enable();
  esp_fill_random(values.data(), sizeof(values));
  bootloader_random_disable();
  return values;
}
#endif

// Separate from Wi-Fi/MQTT profiles so connection trials and their rollbacks
// never change the password printed on the physical receiver.
struct SetupCredentials {
  char password[13]{};

  bool valid() const {
    if (password[12] != '\0') return false;
    for (size_t i = 0; i < 12; ++i)
      if (password[i] == '\0' || std::strchr(SETUP_ALPHABET, password[i]) == nullptr) return false;
    return true;
  }
  bool initialise(const std::array<uint32_t, 3> &randomness) {
    if (valid()) return false;
    for (size_t i = 0; i < 12; ++i)
      password[i] = SETUP_ALPHABET[(randomness[i / 4] >> (8 * (i % 4))) & 31];
    password[12] = '\0';
    return true;
  }
};

inline std::string setup_ssid(const std::string &mac) {
  if (mac.size() != 12) return {};
  std::string suffix = mac.substr(6);
  for (char &c : suffix) {
    if (c >= 'a' && c <= 'f') c -= 'a' - 'A';
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return {};
  }
  return "WaterMeter-" + suffix;
}

}  // namespace water

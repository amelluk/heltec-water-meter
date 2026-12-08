#include "../water_setup.h"
#include "../water_network.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>

static_assert(std::is_trivially_copyable<water::SetupCredentials>::value,
              "Hotspot credentials must survive raw-byte preference storage");
static_assert(sizeof(water::SETUP_ALPHABET) == 33, "Twelve base-32 characters carry 60 random bits");

int main() {
  water::SetupCredentials credentials;
  assert(!credentials.valid());
  assert(credentials.initialise({0x12345678, 0x90ABCDEF, 0x13579BDF}));
  assert(credentials.valid());
  assert(std::strlen(credentials.password) == 12);
  for (char c : std::string(credentials.password)) {
    assert(std::strchr(water::SETUP_ALPHABET, c));
    assert(c != '0' && c != '1' && c != 'I' && c != 'O');
  }
  char saved_password[13];
  std::memcpy(saved_password, credentials.password, sizeof(saved_password));
  assert(!credentials.initialise({0, 0, 0}));
  assert(std::strcmp(saved_password, credentials.password) == 0);

  // A restart restores the same password instead of stranding a setup client.
  unsigned char storage[sizeof(credentials)];
  std::memcpy(storage, &credentials, sizeof(credentials));
  water::SetupCredentials restarted;
  std::memcpy(&restarted, storage, sizeof(restarted));
  assert(restarted.valid());
  assert(!restarted.initialise({0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF}));
  assert(std::strcmp(saved_password, restarted.password) == 0);

  // Repair an invalid persisted format; none of the public fallback strings
  // are accepted as credentials or used to derive the generated password.
  restarted.password[0] = '0';
  assert(!restarted.valid());
  assert(restarted.initialise({0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF}));
  assert(restarted.valid());
  restarted.password[12] = 'X';
  assert(!restarted.valid());
  assert(restarted.initialise({0, 0, 0}));
  assert(restarted.valid());

  assert(water::setup_ssid("001122aabbcc") == "WaterMeter-AABBCC");
  assert(water::setup_ssid("001122000001") == "WaterMeter-000001");
  assert(water::setup_ssid("001122AABBCD") != water::setup_ssid("001122AABBCC"));
  assert(water::setup_ssid("001122AABBCC").size() <= 32);
  assert(water::setup_ssid("short").empty());
  assert(water::setup_ssid("001122ZZZZZZ").empty());
  assert(std::string(water::SETUP_URL) == "http://192.168.4.1/water/network");

  // Changing/rolling back Wi-Fi credentials never changes the independent
  // setup password, so the OLED instructions remain valid after a failed test.
  water::NetworkState network;
  network.rollback();
  assert(std::strcmp(saved_password, credentials.password) == 0);
  std::cout << "Setup hotspot credential and recovery checks passed\n";
}

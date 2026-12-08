#include "../water_network.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>

static_assert(std::is_trivially_copyable<water::NetworkState>::value,
              "Last-good settings and trial must be stored as one flash object");
static_assert(sizeof(water::NetworkState) < 2048, "Keep network state bounded");

int main() {
  const auto setup = water::setup_network_values("water-receiver");
  assert(setup.ssid[0] == 0 && setup.wifi_password[0] == 0);
  assert(setup.mqtt_host[0] == 0 && setup.mqtt_password[0] == 0 && !setup.mqtt_enabled);
  assert(std::strcmp(setup.hostname, "water-receiver") == 0 && setup.mqtt_port == 1883);
  water::NetworkEdit first_setup;
  first_setup.ssid = "New sample Wi-Fi"; first_setup.hostname = "water-receiver";
  first_setup.wifi_edit = water::PasswordEdit::REPLACE; first_setup.wifi_password = "sample-wifi-secret";
  first_setup.mqtt_enabled = false;
  water::NetworkValues provisioned;
  assert(water::apply_network_edit(setup, first_setup, provisioned) == nullptr);
  assert(!provisioned.mqtt_enabled && provisioned.mqtt_host[0] == 0);

  water::NetworkValues initial;
  assert(water::network_copy(initial.ssid, "Sample Wi-Fi"));
  assert(water::network_copy(initial.wifi_password, "sample-wifi-secret"));
  assert(water::network_copy(initial.hostname, "water-receiver"));
  assert(water::network_copy(initial.mqtt_host, "broker.example"));
  assert(water::network_copy(initial.mqtt_password, "sample-mqtt-secret"));
  assert(water::validate_network(initial) == nullptr);
  assert(water::hostname_valid("a"));
  assert(water::hostname_valid("water-02"));
  assert(water::hostname_valid(std::string(31, 'a')));
  assert(!water::hostname_valid(std::string(32, 'a')));
  for (const auto &invalid : {"", "A", "a.local", "-a", "a-", "a b", "a/b"})
    assert(!water::hostname_valid(invalid));
  for (const auto &valid : {"broker", "mqtt.example.org", "192.0.2.10"}) assert(water::broker_valid(valid));
  for (const auto &invalid : {"mqtt://broker", "broker:1883", "broker/path", "broker..example", "256.1.1.1", "127.1", "a b"})
    assert(!water::broker_valid(invalid));
  char small[4]{};
  assert(!water::network_copy(small, "long"));
  assert(!water::network_copy(small, std::string("a\0b", 3)));

  water::NetworkEdit edit;
  edit.ssid = "New sample Wi-Fi"; edit.hostname = "new-water-receiver";
  edit.mqtt_host = "192.0.2.20"; edit.port = 1884;
  edit.mqtt_client_id = "receiver-unique-01"; edit.mqtt_username = "sample-user";
  water::NetworkValues changed;
  assert(water::apply_network_edit(initial, edit, changed) == nullptr);
  assert(std::strcmp(changed.wifi_password, initial.wifi_password) == 0);
  assert(std::strcmp(changed.mqtt_password, initial.mqtt_password) == 0);
  assert(std::strcmp(changed.hostname, "new-water-receiver") == 0 && changed.mqtt_port == 1884);
  edit.wifi_edit = water::PasswordEdit::REPLACE;
  edit.wifi_password = "short";
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.wifi_password = "";
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.wifi_password = std::string(64, 'A');  // 64 hex digits is a valid PSK.
  assert(water::apply_network_edit(initial, edit, changed) == nullptr);
  edit.wifi_password = std::string(64, 'Z');
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.wifi_edit = water::PasswordEdit::CLEAR;
  edit.mqtt_edit = water::PasswordEdit::CLEAR;
  assert(water::apply_network_edit(initial, edit, changed) == nullptr);
  assert(changed.wifi_password[0] == 0 && changed.mqtt_password[0] == 0);
  edit.mqtt_edit = water::PasswordEdit::REPLACE;
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.mqtt_password = "sample-new-secret";
  assert(water::apply_network_edit(initial, edit, changed) == nullptr);
  edit.mqtt_username = std::string(129, 'x');
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.mqtt_username = "sample-user";
  edit.ssid = std::string(33, 's');
  assert(water::apply_network_edit(initial, edit, changed) != nullptr);
  edit.ssid = "New sample Wi-Fi";
  assert(water::apply_network_edit(initial, edit, changed) == nullptr);

  water::NetworkState state;
  state.active = initial; state.initialized = true;
  assert(!state.stage(changed, state.revision + 1)); // Concurrent/stale form.
  assert(state.stage(changed, state.revision));
  assert(std::strcmp(state.active.ssid, initial.ssid) == 0); // Not active before restart.
  assert(!state.stage(initial, state.revision)); // One trial at a time.
  unsigned char staged[sizeof(state)];
  std::memcpy(staged, &state, sizeof(state));
  assert(state.begin_boot());
  assert(state.pending && state.trial_started);
  state.commit();
  assert(!state.pending && !state.trial_started && state.result == water::NetworkResult::SAVED);
  assert(std::strcmp(state.active.ssid, changed.ssid) == 0);
  assert(state.trial.mqtt_password[0] == 0); // No obsolete trial secret retained.

  // An interrupted restart/test must never loop forever on bad credentials.
  water::NetworkState interrupted;
  std::memcpy(&interrupted, staged, sizeof(interrupted));
  assert(interrupted.begin_boot());
  assert(!interrupted.begin_boot());
  assert(!interrupted.pending && interrupted.result == water::NetworkResult::INTERRUPTED);
  assert(std::strcmp(interrupted.active.ssid, initial.ssid) == 0);
  water::NetworkState failed;
  std::memcpy(&failed, staged, sizeof(failed));
  assert(failed.begin_boot());
  failed.rollback();
  assert(failed.result == water::NetworkResult::REVERTED);
  assert(std::strcmp(failed.active.ssid, initial.ssid) == 0);

  // Disabled MQTT needs no broker, preserves credentials, and survives save/restart.
  auto toggle = edit;
  toggle.mqtt_enabled = false;
  toggle.mqtt_host = "";
  toggle.mqtt_edit = water::PasswordEdit::CLEAR;
  water::NetworkValues disabled;
  assert(water::apply_network_edit(initial, toggle, disabled) == nullptr);
  assert(!disabled.mqtt_enabled);
  assert(std::strcmp(disabled.mqtt_host, initial.mqtt_host) == 0);
  assert(std::strcmp(disabled.mqtt_password, initial.mqtt_password) == 0);
  auto empty_broker = disabled;
  water::network_copy(empty_broker.mqtt_host, "");
  assert(water::validate_network(empty_broker) == nullptr);
  empty_broker.mqtt_enabled = true;
  assert(water::validate_network(empty_broker) != nullptr);
  water::NetworkState toggled;
  toggled.active = initial; toggled.initialized = true;
  assert(toggled.stage(disabled, toggled.revision));
  assert(toggled.begin_boot());
  toggled.commit();
  water::NetworkState restored;
  std::memcpy(&restored, &toggled, sizeof(restored));
  assert(!restored.active.mqtt_enabled);
  assert(restored.stage(initial, restored.revision));
  assert(restored.begin_boot());
  restored.rollback();
  assert(!restored.active.mqtt_enabled);

  // Firmware upgrades retain the exact old profile layout and pending trial.
  static_assert(sizeof(water::LegacyNetworkValues) == 838);
  static_assert(sizeof(water::LegacyNetworkState) == 1684);
  water::LegacyNetworkState legacy;
  legacy.active = static_cast<const water::LegacyNetworkValues &>(initial);
  legacy.trial = static_cast<const water::LegacyNetworkValues &>(changed);
  legacy.initialized = true; legacy.pending = true; legacy.revision = 42;
  water::NetworkState upgraded;
  upgraded.migrate(legacy);
  assert(upgraded.active.mqtt_enabled && upgraded.trial.mqtt_enabled);
  assert(upgraded.pending && upgraded.revision == 42);
  assert(std::strcmp(upgraded.active.wifi_password, initial.wifi_password) == 0);
  assert(std::strcmp(upgraded.trial.mqtt_password, changed.mqtt_password) == 0);
  assert(upgraded.begin_boot());
  upgraded.commit();
  upgraded.active.mqtt_enabled = false;
  upgraded.migrate(legacy); // Old preferences never overwrite the new profile.
  assert(!upgraded.active.mqtt_enabled);

  water::NetworkTrial trial;
  trial.start(0);
  assert(!trial.ready(1000, false));
  assert(!trial.ready(2000, true));
  assert(!trial.ready(6999, true));
  assert(trial.ready(7000, true));
  assert(!trial.ready(8000, false));
  assert(!trial.ready(9000, true));
  assert(!trial.ready(13999, true));
  assert(trial.ready(14000, true));
  assert(!trial.expired(89999) && trial.expired(90000));
  trial.finish();
  assert(!trial.expired(100000) && !trial.ready(100000, true));
  std::cout << "Network validation, password handling and rollback checks passed\n";
}

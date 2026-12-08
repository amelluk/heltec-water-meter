#pragma once

#include <cstdint>
#include <cstring>
#include <string>

namespace water {

struct LegacyNetworkValues {
  char ssid[33]{};
  char wifi_password[65]{};
  char hostname[32]{};  // ESPHome device-name buffers are bounded to 31 bytes.
  char mqtt_host[254]{};
  char mqtt_client_id[65]{};  // Empty means an automatically generated unique ID.
  char mqtt_username[129]{};
  char mqtt_password[257]{};
  uint16_t mqtt_port{1883};
};

struct NetworkValues : LegacyNetworkValues {
  bool mqtt_enabled{true};

  // Clear credentials in place. Assigning NetworkValues() creates an 840-byte
  // temporary in the main-task frame on the Xtensa compiler.
  void reset() {
    std::memset(ssid, 0, sizeof(ssid));
    std::memset(wifi_password, 0, sizeof(wifi_password));
    std::memset(hostname, 0, sizeof(hostname));
    std::memset(mqtt_host, 0, sizeof(mqtt_host));
    std::memset(mqtt_client_id, 0, sizeof(mqtt_client_id));
    std::memset(mqtt_username, 0, sizeof(mqtt_username));
    std::memset(mqtt_password, 0, sizeof(mqtt_password));
    mqtt_port = 1883;
    mqtt_enabled = true;
  }
};

template<size_t N> bool network_copy(char (&target)[N], const std::string &value) {
  if (value.size() >= N || value.find('\0') != std::string::npos) return false;
  std::memset(target, 0, N);
  std::memcpy(target, value.data(), value.size());
  return true;
}

// Fresh receivers have no station credentials and start their setup hotspot.
// Existing saved profiles and legacy migrations retain their MQTT selection.
inline NetworkValues setup_network_values(const std::string &hostname) {
  NetworkValues values;
  network_copy(values.hostname, hostname);
  values.mqtt_enabled = false;
  return values;
}

inline bool has_control(const std::string &value) {
  for (unsigned char c : value) if (c < 32 || c == 127) return true;
  return false;
}

inline bool hostname_valid(const std::string &name) {
  if (name.empty() || name.size() > 31 || name.front() == '-' || name.back() == '-') return false;
  for (char c : name)
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-')) return false;
  return true;
}

inline bool broker_valid(const std::string &host) {
  if (host.empty() || host.size() > 253) return false;
  bool numeric = true;
  size_t label_size = 0;
  for (size_t i = 0; i < host.size(); ++i) {
    const char c = host[i];
    if (c == '.') {
      if (label_size == 0 || host[i - 1] == '-') return false;
      label_size = 0;
    } else {
      if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '-')) return false;
      if (c < '0' || c > '9') numeric = false;
      if ((label_size == 0 && c == '-') || ++label_size > 63) return false;
    }
  }
  if (label_size == 0 || host.back() == '-') return false;
  if (numeric) {
    unsigned segments = 0, value = 0, digits = 0;
    for (size_t i = 0; i <= host.size(); ++i) {
      if (i == host.size() || host[i] == '.') {
        if (!digits || digits > 3 || value > 255) return false;
        ++segments; value = digits = 0;
      } else { value = value * 10 + host[i] - '0'; ++digits; }
    }
    return segments == 4;
  }
  return true;
}

inline const char *validate_network(const NetworkValues &values) {
  const std::string ssid(values.ssid), password(values.wifi_password);
  if (ssid.empty() || ssid.size() > 32 || has_control(ssid)) return "Wi-Fi SSID must contain 1–32 bytes without control characters.";
  if (!hostname_valid(values.hostname)) return "Hostname must contain 1–31 lowercase letters, digits or hyphens, without .local or edge hyphens.";
  if (!password.empty()) {
    bool hex_psk = password.size() == 64;
    for (char c : password)
      if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) hex_psk = false;
    if ((!hex_psk && (password.size() < 8 || password.size() > 63)) || has_control(password))
      return "Wi-Fi password must be empty for an open network, 8–63 bytes, or a 64-digit hexadecimal PSK.";
  }
  if (values.mqtt_enabled && !broker_valid(values.mqtt_host)) return "MQTT broker must be a hostname or IPv4 address without a scheme, path or port.";
  if (values.mqtt_port == 0) return "MQTT port must be between 1 and 65535.";
  if (has_control(values.mqtt_client_id) || has_control(values.mqtt_username) || has_control(values.mqtt_password))
    return "MQTT fields cannot contain control characters.";
  return nullptr;
}

enum class PasswordEdit { KEEP, REPLACE, CLEAR };
inline bool password_edit(const std::string &mode, PasswordEdit &edit) {
  if (mode == "keep") edit = PasswordEdit::KEEP;
  else if (mode == "replace") edit = PasswordEdit::REPLACE;
  else if (mode == "clear") edit = PasswordEdit::CLEAR;
  else return false;
  return true;
}

struct NetworkEdit {
  std::string ssid, hostname, mqtt_host, mqtt_client_id, mqtt_username;
  std::string wifi_password, mqtt_password;
  uint32_t revision{0};
  uint16_t port{1883};
  bool mqtt_enabled{true};
  PasswordEdit wifi_edit{PasswordEdit::KEEP};
  PasswordEdit mqtt_edit{PasswordEdit::KEEP};
};

inline const char *apply_network_edit(const NetworkValues &previous, const NetworkEdit &edit, NetworkValues &out) {
  if (edit.wifi_edit == PasswordEdit::REPLACE && edit.wifi_password.empty()) return "Enter a new Wi-Fi password, or explicitly choose an open network.";
  if (edit.mqtt_enabled && edit.mqtt_edit == PasswordEdit::REPLACE && edit.mqtt_password.empty()) return "Enter a new MQTT password, or explicitly choose to clear it.";
  out = previous;
  if (!network_copy(out.ssid, edit.ssid) || !network_copy(out.hostname, edit.hostname))
    return "A network field exceeds its maximum length.";
  out.mqtt_enabled = edit.mqtt_enabled;
  if (edit.wifi_edit == PasswordEdit::CLEAR) network_copy(out.wifi_password, "");
  else if (edit.wifi_edit == PasswordEdit::REPLACE && !network_copy(out.wifi_password, edit.wifi_password)) return "Wi-Fi password is too long.";
  if (edit.mqtt_enabled) {
    if (!network_copy(out.mqtt_host, edit.mqtt_host) || !network_copy(out.mqtt_client_id, edit.mqtt_client_id) ||
        !network_copy(out.mqtt_username, edit.mqtt_username)) return "A network field exceeds its maximum length.";
    out.mqtt_port = edit.port;
    if (edit.mqtt_edit == PasswordEdit::CLEAR) network_copy(out.mqtt_password, "");
    else if (edit.mqtt_edit == PasswordEdit::REPLACE && !network_copy(out.mqtt_password, edit.mqtt_password)) return "MQTT password is too long.";
  }
  return validate_network(out);
}

enum class NetworkResult : uint8_t { NONE, SAVED, REVERTED, INTERRUPTED };

// Retain the previous on-flash layout for a one-time upgrade.
struct LegacyNetworkState {
  LegacyNetworkValues active{}, trial{};
  uint32_t revision{1};
  bool initialized{false}, pending{false}, trial_started{false};
  NetworkResult result{NetworkResult::NONE};
};

// Both the last known configuration and a proposed trial are saved atomically.
// A reset during an unfinished trial always chooses the previous configuration.
struct NetworkState {
  NetworkValues active{};
  NetworkValues trial{};
  uint32_t revision{1};
  bool initialized{false};
  bool pending{false};
  bool trial_started{false};
  NetworkResult result{NetworkResult::NONE};

  void migrate(const LegacyNetworkState &legacy) {
    if (initialized || !legacy.initialized) return;
    static_cast<LegacyNetworkValues &>(active) = legacy.active;
    static_cast<LegacyNetworkValues &>(trial) = legacy.trial;
    revision = legacy.revision;
    initialized = legacy.initialized;
    pending = legacy.pending;
    trial_started = legacy.trial_started;
    result = legacy.result;
  }

  bool stage(const NetworkValues &candidate, uint32_t expected_revision) {
    if (pending || expected_revision != revision || validate_network(candidate) != nullptr) return false;
    trial = candidate;
    pending = true;
    trial_started = false;
    ++revision;
    return true;
  }
  bool begin_boot() {
    if (!pending) return false;
    if (trial_started) {
      rollback(NetworkResult::INTERRUPTED);
      return false;
    }
    trial_started = true;
    return true;
  }
  void commit() {
    if (!pending || !trial_started) return;
    active = trial;
    pending = trial_started = false;
    result = NetworkResult::SAVED;
    ++revision;
    // Do not retain an obsolete copy of passwords after confirming a change.
    trial.reset();
  }
  void rollback(NetworkResult reason = NetworkResult::REVERTED) {
    pending = trial_started = false;
    trial.reset();
    result = reason;
    ++revision;
  }
};

class NetworkTrial {
 public:
  static constexpr uint64_t TIMEOUT_MS = 90000;
  void start(uint64_t now) { started_ = now; running_ = true; connected_ = false; }
  // A short stable connection is enough to validate Wi-Fi. A bad MQTT address
  // does not lock out the web page: the user can reconnect here to correct it.
  bool ready(uint64_t now, bool wifi_connected) {
    if (!running_) return false;
    if (!wifi_connected) connected_ = false;
    else if (!connected_) { connected_ = true; connected_since_ = now; }
    return connected_ && now - connected_since_ >= 5000;
  }
  bool expired(uint64_t now) const { return running_ && now - started_ >= TIMEOUT_MS; }
  bool running() const { return running_; }
  void finish() { running_ = false; }
 private:
  uint64_t started_{0}, connected_since_{0};
  bool running_{false}, connected_{false};
};

// RAM-only settings stay immutable for this boot, including the hostname
// buffer referenced by ESPHome. Edits are staged separately until a restart.
struct NetworkRuntime {
  NetworkValues values{};
  NetworkTrial connection_test{};
  std::string effective_client_id;
  std::string use_address;
  std::string message;
  uint64_t reboot_at_ms{0};
  uint64_t last_save_attempt_ms{0};
  bool ready{false};
  bool storage_error{false};
  std::string setup_ssid;
  bool setup_active{false};
};

}  // namespace water

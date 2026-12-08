#pragma once

#include <array>
#include <cstdio>
#include <cstdint>
#include <string>
#include "water_history.h"
#include "water_monthly.h"

namespace water {

struct MeterIdentity {
  uint32_t id{0};
  uint16_t manufacturer{0};
  uint8_t version{0};
  uint8_t device_type{0};

  bool valid() const { return id != 0 && manufacturer != 0; }
  bool operator==(const MeterIdentity &other) const {
    return id == other.id && manufacturer == other.manufacturer &&
        version == other.version && device_type == other.device_type;
  }
  bool operator!=(const MeterIdentity &other) const { return !(*this == other); }
  std::string id_text() const {
    char text[9];
    snprintf(text, sizeof(text), "%08X", static_cast<unsigned>(id));
    return text;
  }
  std::string key() const {
    char text[20];
    snprintf(text, sizeof(text), "%04X-%08X-%02X-%02X", manufacturer,
             static_cast<unsigned>(id), version, device_type);
    return text;
  }
  std::string manufacturer_text() const {
    char text[4] = {static_cast<char>(((manufacturer >> 10) & 31) + '@'),
                    static_cast<char>(((manufacturer >> 5) & 31) + '@'),
                    static_cast<char>((manufacturer & 31) + '@'), 0};
    for (size_t i = 0; i < 3; ++i)
      if (text[i] < 'A' || text[i] > 'Z') return "Unknown";
    return text;
  }
  static bool parse_key(const std::string &text, MeterIdentity &out) {
    if (text.size() != 19 || text[4] != '-' || text[13] != '-' || text[16] != '-') return false;
    const auto hex = [&](size_t begin, size_t length, uint32_t &value) {
      value = 0;
      for (size_t i = begin; i < begin + length; ++i) {
        const char c = text[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' :
            c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
        if (digit < 0) return false;
        value = value * 16 + digit;
      }
      return true;
    };
    uint32_t manufacturer, id, version, type;
    if (!hex(0, 4, manufacturer) || !hex(5, 8, id) || !hex(14, 2, version) || !hex(17, 2, type)) return false;
    MeterIdentity parsed{id, static_cast<uint16_t>(manufacturer), static_cast<uint8_t>(version), static_cast<uint8_t>(type)};
    if (!parsed.valid()) return false;
    out = parsed;
    return true;
  }
};

// Selection and consumption/history are one flash object, so a reset cannot
// restore a new meter ID alongside another meter's persisted usage.
struct LegacyMeterProfile {
  MeterIdentity selected{};
  Consumption consumption{};
  History history{};

  bool select(const MeterIdentity &identity) {
    if (!identity.valid() || identity == selected) return false;
    selected = identity;
    consumption = Consumption();
    history = History();
    return true;
  }
};

// This is an on-flash format. A layout change requires a new storage key and
// migration from v1, rather than silently losing a receiver's saved history.
static_assert(sizeof(Consumption) == 40 && sizeof(History) == 1008 && sizeof(LegacyMeterProfile) == 1056,
              "MeterProfile v1 flash layout changed; add a migration before updating firmware");

struct MeterProfile : LegacyMeterProfile {
  MonthlyHistory monthly{};
  bool select(const MeterIdentity &identity) {
    if (!LegacyMeterProfile::select(identity)) return false;
    monthly = MonthlyHistory();
    return true;
  }
  bool migrate(const LegacyMeterProfile &legacy) {
    if (selected.valid() || !legacy.selected.valid()) return false;
    static_cast<LegacyMeterProfile &>(*this) = legacy;
    monthly.migrate(consumption, history);
    return true;
  }
  void record(uint32_t total, uint32_t epoch, uint32_t day_key, uint32_t date, uint32_t max_gap_s = 120) {
    consumption.record(total, epoch, day_key, max_gap_s);
    history.record(epoch, date, consumption, max_gap_s);
    monthly.record(total, epoch, date, max_gap_s);
  }
};
static_assert(sizeof(MonthlyHistory) == 208 && sizeof(MeterProfile) == 1264,
              "MeterProfile v2 flash layout changed; add a migration before updating firmware");

struct DiscoveredMeter {
  MeterIdentity identity{};
  uint64_t last_seen_ms{0};
  uint64_t last_decoded_ms{0};
  uint32_t frames{0};
  uint32_t total_litres{0};
  int rssi_dbm{0};
  bool supported{false};
};

class Discovery {
 public:
  static constexpr uint64_t SCAN_MS = 90000;
  static constexpr uint64_t SELECTION_TTL_MS = 300000;

  void start(uint64_t now_ms) {
    meters_ = {};
    deadline_ms_ = now_ms + SCAN_MS;
    started_ = true;
    stopped_ = false;
    list_full_ = false;
  }
  void stop() { stopped_ = true; }
  bool scanning(uint64_t now_ms) const { return started_ && !stopped_ && now_ms < deadline_ms_; }
  bool started() const { return started_; }
  bool list_full() const { return list_full_; }
  uint64_t remaining_seconds(uint64_t now_ms) const {
    return scanning(now_ms) ? (deadline_ms_ - now_ms + 999) / 1000 : 0;
  }
  void observe(const MeterIdentity &identity, int rssi_dbm, bool decoded,
               uint32_t total_litres, uint64_t now_ms) {
    if (!scanning(now_ms) || !identity.valid()) return;
    DiscoveredMeter *slot = nullptr;
    for (auto &meter : meters_)
      if (meter.identity == identity) slot = &meter;
    if (slot == nullptr) {
      for (auto &meter : meters_)
        if (!meter.identity.valid()) { slot = &meter; break; }
      if (slot == nullptr) {
        list_full_ = true;
        // Prefer retaining successfully decoded water meters over unknowns.
        for (auto &meter : meters_)
          if (slot == nullptr || (slot->supported && !meter.supported) ||
              (slot->supported == meter.supported && meter.last_seen_ms < slot->last_seen_ms)) slot = &meter;
        if (slot->supported && !decoded) return;
      }
      *slot = DiscoveredMeter();
      slot->identity = identity;
    }
    slot->last_seen_ms = now_ms;
    slot->rssi_dbm = rssi_dbm;
    ++slot->frames;
    if (decoded) {
      slot->supported = true;
      slot->last_decoded_ms = now_ms;
      slot->total_litres = total_litres;
    }
  }
  bool selectable(const DiscoveredMeter &meter, uint64_t now_ms) const {
    return meter.identity.valid() && meter.supported && now_ms >= meter.last_decoded_ms &&
        now_ms - meter.last_decoded_ms <= SELECTION_TTL_MS;
  }
  bool can_select(const MeterIdentity &identity, uint64_t now_ms) const {
    for (const auto &meter : meters_)
      if (meter.identity == identity) return selectable(meter, now_ms);
    return false;
  }
  const std::array<DiscoveredMeter, 32> &meters() const { return meters_; }

 private:
  std::array<DiscoveredMeter, 32> meters_{};
  uint64_t deadline_ms_{0};
  bool started_{false};
  bool stopped_{false};
  bool list_full_{false};
};

enum class ConfigAction { START_SCAN, STOP_SCAN, SELECT_METER };
struct ConfigCommand {
  uint32_t request_id{0};
  ConfigAction action{ConfigAction::START_SCAN};
  MeterIdentity meter{};
  MeterIdentity expected_previous{};
};

}  // namespace water

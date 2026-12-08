#pragma once

#include "water_config.h"
#include <ArduinoJson.h>
#include <limits>
#include <memory>
#include <new>

namespace water {
inline constexpr size_t BACKUP_MAX_BYTES = 16384;
inline constexpr uint32_t BACKUP_MIN_EPOCH = 1577836800U;
inline constexpr uint32_t BACKUP_MAX_EPOCH = 4102444800U;

inline bool backup_date(uint32_t date, uint32_t &day_key) {
  const unsigned year = date / 10000, month = date / 100 % 100, day = date % 100;
  if (year < 2020 || year > 2099 || month < 1 || month > 12) return false;
  const bool leap = year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
  const unsigned months[] = {31, 28U + leap, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (day < 1 || day > months[month - 1]) return false;
  unsigned doy = day;
  for (unsigned m = 1; m < month; ++m) doy += months[m - 1];
  day_key = year * 1000 + doy;
  return true;
}

inline const char *can_restore_consumption(const MeterProfile &backup, const MeterIdentity &selected,
                                          uint32_t now, bool network_pending) {
  if (network_pending) return "Wait for the network change to finish before restoring.";
  if (selected.valid() && selected != backup.selected)
    return "Backup belongs to a different meter. Select the matching meter first.";
  if (backup.history.last_epoch() && !now) return "Wait for clock synchronisation before restoring.";
  if (backup.history.last_epoch() > now) return "Backup is dated in the future. Check the receiver clock.";
  return nullptr;
}

inline void export_consumption(JsonDocument &doc, const MeterProfile &profile, const char *timezone) {
  doc["format"] = "water-consumption";
  doc["version"] = 2;
  doc["timezone"] = timezone;
  doc["meter"] = profile.selected.key();
  const auto s = profile.consumption.saved_state();
  auto c = doc["consumption"].to<JsonObject>();
  c["day_litres"] = s.day_litres; c["hour_litres"] = s.hour_litres;
  c["last_total"] = s.last_total; c["last_epoch"] = s.last_epoch;
  c["day_key"] = s.day_key; c["hour_key"] = s.hour_key;
  c["initialised"] = s.initialised;
  c["day_partial"] = s.day_partial; c["hour_partial"] = s.hour_partial;
  auto history = doc["history"].to<JsonObject>();
  history["last_epoch"] = profile.history.last_epoch();
  history["last_date"] = profile.history.last_date_key();
  history["next_day"] = profile.history.next_day();
  auto append = [](JsonArray array, const auto &buckets) {
    for (size_t i = 0; i < buckets.size(); ++i) {
      const auto &bucket = buckets[i];
      if (!bucket.key) continue;
      auto item = array.add<JsonObject>();
      item["slot"] = i; item["key"] = bucket.key;
      item["litres"] = bucket.litres; item["partial"] = bucket.partial;
    }
  };
  append(history["hours"].to<JsonArray>(), profile.history.hours());
  append(history["days"].to<JsonArray>(), profile.history.days());
  auto monthly = doc["monthly"].to<JsonObject>();
  monthly["initialised"] = profile.monthly.initialised();
  monthly["last_total"] = profile.monthly.last_total();
  monthly["last_epoch"] = profile.monthly.last_epoch();
  monthly["last_month"] = profile.monthly.last_month();
  append(monthly["months"].to<JsonArray>(), profile.monthly.months());
}

// Keep the bounded restore workspace off both the HTTP and main-task stacks.
struct ConsumptionRestoreWorkspace {
  MeterProfile candidate{};
  std::array<HistoryBucket, 48> hours{};
  std::array<HistoryBucket, 14> days{};
  std::array<HistoryBucket, 12> months{};
};

// Parse into a temporary profile. The caller checks meter/time against the live
// receiver and commits atomically only after every field has been validated.
inline const char *parse_consumption(JsonVariantConst doc, const char *timezone, MeterProfile &out) {
  if (doc["format"] != "water-consumption" || !doc["version"].is<unsigned>() || (doc["version"].as<unsigned>() != 1 && doc["version"].as<unsigned>() != 2))
    return "Choose a supported consumption backup, not a configuration export.";
  if (!doc["timezone"].is<const char *>() || std::string(doc["timezone"].as<const char *>()) != timezone)
    return "Backup timezone does not match this receiver.";
  std::unique_ptr<ConsumptionRestoreWorkspace> workspace(new (std::nothrow) ConsumptionRestoreWorkspace());
  if (!workspace) return "Not enough memory to validate the backup. Current data was kept.";
  auto &candidate = workspace->candidate;
  if (!doc["meter"].is<const char *>() || !MeterIdentity::parse_key(doc["meter"].as<const char *>(), candidate.selected))
    return "Backup meter identity is invalid.";
  auto c = doc["consumption"];
  for (const char *key : {"day_litres", "hour_litres", "last_total", "last_epoch", "day_key", "hour_key"})
    if (!c[key].is<uint32_t>()) return "Consumption counters are missing or outside their supported range.";
  for (const char *key : {"initialised", "day_partial", "hour_partial"})
    if (!c[key].is<bool>()) return "Consumption flags are invalid.";
  Consumption::SavedState state{c["day_litres"].as<uint32_t>(), c["hour_litres"].as<uint32_t>(),
      c["last_total"], c["last_epoch"], c["day_key"], c["hour_key"], c["initialised"], c["day_partial"], c["hour_partial"]};
  auto h = doc["history"];
  if (!h["last_epoch"].is<uint32_t>() || !h["last_date"].is<uint32_t>() || !h["next_day"].is<unsigned>() ||
      h["next_day"].as<unsigned>() >= 14 || !h["hours"].is<JsonArrayConst>() || !h["days"].is<JsonArrayConst>() ||
      h["hours"].size() > 48 || h["days"].size() > 14)
    return "History metadata or bucket counts are invalid.";
  const uint32_t epoch = h["last_epoch"], date = h["last_date"];
  uint32_t day_key = 0;
  if (state.initialised) {
    if (state.last_epoch < BACKUP_MIN_EPOCH || state.last_epoch >= BACKUP_MAX_EPOCH ||
        state.hour_key != state.last_epoch / 3600 || epoch != state.last_epoch ||
        !backup_date(date, day_key) || day_key != state.day_key || state.hour_litres > state.day_litres)
      return "Consumption and history baselines do not match.";
  } else if (state.day_litres || state.hour_litres || state.last_total || state.last_epoch || state.day_key ||
             state.hour_key || epoch || date || h["hours"].size() || h["days"].size() || h["next_day"].as<unsigned>())
    return "An empty backup cannot contain consumption or history.";
  auto &hours = workspace->hours;
  auto &days = workspace->days;
  auto read = [&](JsonArrayConst input, auto &buckets, bool hourly) -> bool {
    for (auto item : input) {
      if (!item["slot"].template is<unsigned>() || !item["key"].template is<uint32_t>() ||
          !item["litres"].template is<uint32_t>() || !item["partial"].template is<bool>()) return false;
      const unsigned slot = item["slot"].template as<unsigned>();
      const uint32_t key = item["key"].template as<uint32_t>();
      uint32_t ignored;
      if (slot >= buckets.size() || buckets[slot].key || !key) return false;
      if (hourly ? (key % 48 != slot || key < BACKUP_MIN_EPOCH / 3600 || key > state.hour_key) :
          (!backup_date(key, ignored) || key > date)) return false;
      for (const auto &other : buckets) if (other.key == key) return false;
      buckets[slot] = {item["litres"].template as<uint32_t>(), key, item["partial"].template as<bool>()};
    }
    return true;
  };
  if (!read(h["hours"], hours, true) || !read(h["days"], days, false)) return "History buckets contain invalid or duplicate entries.";
  if (state.initialised) {
    const auto &hour = hours[state.hour_key % 48];
    bool matched_day = false;
    for (const auto &day : days) if (day.key == date)
      matched_day = day.litres == state.day_litres && day.partial == state.day_partial;
    if (hour.key != state.hour_key || hour.litres != state.hour_litres || hour.partial != state.hour_partial || !matched_day)
      return "Current history buckets do not match the saved counters.";
  }
  candidate.consumption.restore_state(state);
  candidate.history.restore_state(hours, days, epoch, date, h["next_day"]);
  if (doc["version"].as<unsigned>() == 1) {
    candidate.monthly.migrate(candidate.consumption, candidate.history);
  } else {
    const auto monthly = doc["monthly"];
    if (!monthly["initialised"].is<bool>() || monthly["initialised"].as<bool>() != state.initialised ||
        !monthly["last_total"].is<uint32_t>() || monthly["last_total"].as<uint32_t>() != state.last_total ||
        !monthly["last_epoch"].is<uint32_t>() || monthly["last_epoch"].as<uint32_t>() != state.last_epoch ||
        !monthly["last_month"].is<uint32_t>() || monthly["last_month"].as<uint32_t>() != date / 100 ||
        !monthly["months"].is<JsonArrayConst>() || monthly["months"].size() > 12)
      return "Monthly baselines do not match consumption.";
    auto &months = workspace->months;
    for (auto item : monthly["months"].as<JsonArrayConst>()) {
      if (!item["slot"].is<unsigned>() || !item["key"].is<uint32_t>() ||
          !item["litres"].is<uint32_t>() || !item["partial"].is<bool>()) return "Invalid monthly bucket.";
      const unsigned slot = item["slot"], key = item["key"];
      const unsigned serial = (key / 100) * 12 + key % 100 - 1;
      const unsigned last_serial = (date / 10000) * 12 + date / 100 % 100 - 1;
      if (!state.initialised || slot >= 12 || !month_key_valid(key) || month_slot(key) != slot || months[slot].key ||
          serial > last_serial || last_serial - serial >= 12) return "Invalid or duplicate monthly history.";
      months[slot] = {item["litres"].as<uint32_t>(), key, item["partial"].as<bool>()};
    }
    if (state.initialised && (months[month_slot(date / 100)].key != date / 100 ||
        months[month_slot(date / 100)].litres < state.day_litres)) return "Current monthly counter is inconsistent.";
    candidate.monthly.restore_state(months, state.last_total, state.last_epoch, date / 100, state.initialised);
  }
  out = candidate;
  return nullptr;
}
}  // namespace water

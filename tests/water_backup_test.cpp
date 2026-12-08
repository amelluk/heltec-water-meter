#include "../water_backup.h"
#include <cassert>
#include <cstring>
#include <fstream>
#include <ctime>
#include <functional>
#include <iostream>

int main() {
  constexpr auto TZ = "Europe/London";
  constexpr uint32_t EPOCH = 1796727500;
  water::MeterProfile profile;
  assert(profile.select({0x001234AB, 0x4C30, 0x58, 4}));
  profile.record(1000, EPOCH, 2026342, 20261208);
  profile.record(1025, EPOCH + 10, 2026342, 20261208);
  JsonDocument doc;
  water::export_consumption(doc, profile, TZ);
  std::string json;
  serializeJson(doc, json);
  assert(json.size() < water::BACKUP_MAX_BYTES);
  std::ofstream("/tmp/water-consumption-test.json") << json;
  JsonDocument parsed;
  assert(!deserializeJson(parsed, json));
  water::MeterProfile restored;
  assert(!water::parse_consumption(parsed, TZ, restored));
  assert(restored.selected == profile.selected);
  assert(restored.consumption.day_litres() == 25);
  assert(restored.consumption.hour_litres() == 25);
  JsonDocument roundtrip;
  water::export_consumption(roundtrip, restored, TZ);
  std::string again; serializeJson(roundtrip, again);
  assert(json == again);
  restored.consumption.record(1032, EPOCH + 20, 2026342);
  assert(restored.consumption.day_litres() == 32 && restored.consumption.hour_litres() == 32);

  auto reject = [&](std::function<void(JsonDocument &)> mutate) {
    JsonDocument broken; assert(!deserializeJson(broken, json)); mutate(broken);
    water::MeterProfile unchanged = profile;
    assert(water::parse_consumption(broken, TZ, unchanged));
    assert(unchanged.selected == profile.selected && unchanged.consumption.day_litres() == 25);
  };
  reject([](auto &d) { d["version"] = 3; });
  reject([](auto &d) { d["format"] = "water-configuration"; });
  reject([](auto &d) { d["timezone"] = "UTC"; });
  reject([](auto &d) { d["meter"] = "invalid"; });
  reject([](auto &d) { d["consumption"]["day_litres"] = -1; });
  reject([](auto &d) { d["consumption"]["day_litres"] = 4294967296ULL; });
  reject([](auto &d) { d["consumption"]["hour_litres"] = "25"; });
  reject([](auto &d) { d["consumption"].remove("last_total"); });
  reject([](auto &d) { d["consumption"]["day_partial"] = 1; });
  reject([](auto &d) { d["consumption"]["hour_key"] = 1; });
  reject([](auto &d) { d["consumption"]["initialised"] = false; });
  reject([](auto &d) { d["history"]["last_epoch"] = 1; });
  reject([](auto &d) { d["history"]["last_date"] = 20260230; });
  reject([](auto &d) { d["history"]["next_day"] = 14; });
  reject([](auto &d) { d["history"]["hours"][0]["slot"] = 48; });
  reject([](auto &d) { d["history"]["hours"][0]["key"] = 1; });
  reject([](auto &d) { d["history"]["hours"][0]["litres"] = 24; });
  reject([](auto &d) { d["history"]["days"][0]["litres"] = 24; });
  reject([](auto &d) { d["history"]["hours"].add(d["history"]["hours"][0]); });
  reject([](auto &d) { d["history"]["days"].add(d["history"]["days"][0]); });
  reject([](auto &d) { d["history"]["days"].clear(); });
  assert(!water::can_restore_consumption(profile, profile.selected, EPOCH + 100, false));
  assert(!water::can_restore_consumption(profile, {}, EPOCH + 100, false));
  assert(water::can_restore_consumption(profile, {0x001234AC, 0x4C30, 0x58, 4}, EPOCH + 100, false));
  assert(water::can_restore_consumption(profile, profile.selected, 0, false));
  assert(water::can_restore_consumption(profile, profile.selected, EPOCH, false));
  assert(water::can_restore_consumption(profile, profile.selected, EPOCH + 100, true));

  // v1 JSON remains importable; retained daily values seed partial months.
  JsonDocument v1; assert(!deserializeJson(v1, json));
  v1["version"] = 1; v1.remove("monthly");
  assert(!water::parse_consumption(v1, TZ, restored));
  assert(restored.monthly.months()[11].litres == 25 && restored.monthly.months()[11].partial);
  reject([](auto &d) { d.remove("monthly"); });
  reject([](auto &d) { d["monthly"]["last_total"] = 1; });
  reject([](auto &d) { d["monthly"]["last_month"] = 202613; });
  reject([](auto &d) { d["monthly"]["months"][0]["slot"] = 12; });
  reject([](auto &d) { d["monthly"]["months"][0]["litres"] = -1; });
  reject([](auto &d) { d["monthly"]["months"][0]["key"] = 202512; });
  reject([](auto &d) { d["monthly"]["months"].add(d["monthly"]["months"][0]); });

  // A newly selected meter with no reading yet can also be backed up/restored.
  water::MeterProfile empty; empty.select(profile.selected);
  JsonDocument blank; water::export_consumption(blank, empty, TZ);
  assert(!water::parse_consumption(blank, TZ, restored));
  assert(!restored.consumption.saved_state().initialised && !restored.history.last_epoch());

  // Fill and wrap both history rings, then preserve every slot through JSON.
  water::MeterProfile full; full.select(profile.selected);
  for (unsigned i = 0; i < 24 * 16; ++i) {
    const time_t epoch = EPOCH - 15 * 86400 + i * 3600;
    std::tm local{}; gmtime_r(&epoch, &local); // December: London is UTC.
    full.record(10000 + i * 10, epoch, (local.tm_year + 1900) * 1000 + local.tm_yday + 1,
        (local.tm_year + 1900) * 10000 + (local.tm_mon + 1) * 100 + local.tm_mday);
  }
  auto months = full.monthly.months();
  for (unsigned month = 1; month <= 12; ++month)
    if (!months[month - 1].key) months[month - 1] = {1234, 202600 + month, true};
  full.monthly.restore_state(months, full.monthly.last_total(), full.monthly.last_epoch(), full.monthly.last_month(), true);
  JsonDocument complete; water::export_consumption(complete, full, TZ);
  assert(complete["history"]["hours"].size() == 48 && complete["history"]["days"].size() == 14);
  assert(complete["monthly"]["months"].size() == 12);
  std::string formatted; serializeJsonPretty(complete, formatted);
  assert(formatted.size() <= water::BACKUP_MAX_BYTES);
  std::ofstream("/tmp/water-consumption-full-test.json") << formatted;
  assert(!water::parse_consumption(complete, TZ, restored));
  JsonDocument complete_again; water::export_consumption(complete_again, restored, TZ);
  std::string full_again; serializeJsonPretty(complete_again, full_again);
  assert(formatted == full_again);
  std::cout << "Consumption JSON round-trip, rejection and restore policy checks passed\n";
}

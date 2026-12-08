#include "../water_history.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>

static_assert(std::is_trivially_copyable<water::History>::value,
              "History must support raw-byte ESPHome persistence");

int main() {
  water::Consumption usage;
  water::History history;
  const auto record = [&](uint32_t total, uint32_t epoch, uint32_t day, uint32_t date) {
    usage.record(total, epoch, day);
    history.record(epoch, date, usage);
  };
  constexpr uint32_t HOUR_END = 1796727595;
  constexpr uint32_t HOUR_START = 1796727604;
  record(100, 0, 0, 0);
  assert(history.last_epoch() == 0);
  record(100, HOUR_END - 9, 2026342, 20261208);
  record(107, HOUR_END, 2026342, 20261208);
  const auto old_hour = HOUR_END / 3600;
  assert(history.hours()[old_hour % 48].litres == 7);
  record(110, HOUR_START, 2026342, 20261208);
  assert(history.hours()[old_hour % 48].litres == 7);
  assert(history.hours()[(HOUR_START / 3600) % 48].litres == 3);
  assert(!history.hours()[(HOUR_START / 3600) % 48].partial);

  // Snapshot recovery preserves bars after a restart, and the next current
  // summary replaces the bucket instead of double-counting its existing use.
  unsigned char saved[sizeof(history)];
  std::memcpy(saved, &history, sizeof(history));
  water::History restored;
  std::memcpy(&restored, saved, sizeof(restored));
  usage.record(115, HOUR_START + 9, 2026342);
  restored.record(HOUR_START + 9, 20261208, usage);
  assert(restored.hours()[(HOUR_START / 3600) % 48].litres == 8);

  // A long gap crossing hours leaves skipped hours absent and marks both
  // the old tail and the new partial period honestly.
  usage.record(200, HOUR_START + 10800, 2026342);
  restored.record(HOUR_START + 10800, 20261208, usage);
  assert(restored.hours()[(HOUR_START / 3600) % 48].partial);
  assert(restored.hours()[((HOUR_START / 3600) + 1) % 48].key == 0);
  assert(restored.hours()[((HOUR_START / 3600) + 3) % 48].partial);

  // Both sides of an unobserved midnight are partial. Daily totals come from
  // the counter, not a sum of potentially incomplete hourly bars.
  usage.record(300, HOUR_START + 86400, 2026343);
  restored.record(HOUR_START + 86400, 20261209, usage);
  bool old_day_partial = false;
  for (const auto &day : restored.days())
    if (day.key == 20261208) old_day_partial = day.partial;
  assert(old_day_partial);

  // Retention is bounded; modulo reuse does not confuse different UTC hours.
  water::History bounded;
  for (uint32_t index = 0; index < 80; ++index) {
    usage.record(1000 + index, HOUR_START + index * 3600, 2026342 + index / 24);
    bounded.record(HOUR_START + index * 3600, 20261208 + index / 24, usage);
  }
  const auto last_hour = bounded.last_epoch() / 3600;
  for (uint32_t offset = 0; offset < 48; ++offset)
    assert(bounded.hours()[(last_hour - offset) % 48].key == last_hour - offset);
  water::History daily_retention;
  for (uint32_t index = 0; index < 20; ++index) {
    usage.record(2000 + index, HOUR_START + index * 86400, 2026342 + index);
    daily_retention.record(HOUR_START + index * 86400, 20261208 + index, usage);
  }
  for (const auto &day : daily_retention.days()) assert(day.key >= 20261214);

  // The two repeated local 01:00 periods at autumn DST remain separate bars.
  water::History dst;
  water::Consumption dst_usage;
  dst_usage.record(10, 1792889995, 2026298);
  dst.record(1792889995, 20261025, dst_usage);
  dst_usage.record(14, 1792890004, 2026298);
  dst.record(1792890004, 20261025, dst_usage);
  assert(dst.hours()[(1792889995 / 3600) % 48].key !=
         dst.hours()[(1792890004 / 3600) % 48].key);

  // Reject future-dated history after a backwards wall-clock correction.
  dst_usage.record(15, HOUR_START, 2026342);
  dst.record(HOUR_START, 20261208, dst_usage);
  dst_usage.record(16, 1792890004, 2026298);
  dst.record(1792890004, 20261025, dst_usage);
  for (const auto &day : dst.days()) assert(day.key == 0 || day.key == 20261025);
  std::cout << "Water history behaviour checks passed\n";
}

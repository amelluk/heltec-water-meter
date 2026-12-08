#include "../water_config.h"
#include <cassert>
#include <cstring>
#include <ctime>
#include <iostream>

static uint32_t utc(int year, int month, int day, int hour = 0, int minute = 0, int second = 0) {
  std::tm t{}; t.tm_year = year - 1900; t.tm_mon = month - 1; t.tm_mday = day;
  t.tm_hour = hour; t.tm_min = minute; t.tm_sec = second;
  return timegm(&t);
}
int main() {
  water::MonthlyHistory monthly;
  const auto start = utc(2026, 1, 31, 23, 59, 45);
  monthly.record(1000, start, 20260131);
  monthly.record(1020, start + 10, 20260131);
  assert(monthly.months()[0].litres == 20 && monthly.months()[0].partial);
  monthly.record(1027, start + 19, 20260201);
  assert(monthly.months()[1].litres == 7 && !monthly.months()[1].partial);
  monthly.record(1040, start + 7200, 20260201); // Same month: cumulative delta recovers a gap.
  assert(monthly.months()[1].litres == 20);
  monthly.record(1050, utc(2026, 3, 1), 20260301);
  assert(monthly.months()[1].partial);
  assert(monthly.months()[2].litres == 0 && monthly.months()[2].partial);
  monthly.record(1054, utc(2026, 3, 1) + 9, 20260301);
  assert(monthly.months()[2].litres == 4);
  monthly.record(2, utc(2026, 3, 1) + 18, 20260301); // Meter reset never underflows.
  assert(monthly.months()[2].litres == 4);
  monthly.record(7, utc(2026, 3, 1) + 27, 20260301);
  assert(monthly.months()[2].litres == 9);

  water::MonthlyHistory year;
  year.record(100, utc(2026, 12, 31, 23, 59, 55), 20261231);
  year.record(105, utc(2027, 1, 1, 0, 0, 4), 20270101);
  assert(year.months()[0].key == 202701 && year.months()[0].litres == 5 && !year.months()[0].partial);
  water::MonthlyHistory bst;
  bst.record(200, utc(2026, 7, 31, 22, 59, 55), 20260731);
  bst.record(208, utc(2026, 7, 31, 23, 0, 4), 20260801); // Local month changes before UTC date.
  assert(bst.months()[7].key == 202608 && bst.months()[7].litres == 8);

  water::MonthlyHistory ring;
  for (unsigned i = 0; i < 14; ++i) {
    const unsigned y = 2025 + i / 12, m = i % 12 + 1;
    ring.record(1000 + 100 * i, utc(y, m, 1), y * 10000 + m * 100 + 1);
    ring.record(1010 + 100 * i, utc(y, m, 1) + 9, y * 10000 + m * 100 + 1);
  }
  unsigned count = 0;
  for (const auto &bucket : ring.months()) { if (bucket.key) ++count; assert(bucket.key >= 202503 && bucket.litres == 10); }
  assert(count == 12);
  water::MonthlyHistory restored;
  std::memcpy(&restored, &ring, sizeof(ring));
  restored.record(2320, utc(2026, 2, 1) + 18, 20260201);
  assert(restored.months()[1].litres == 20);
  restored.record(2400, utc(2028, 1, 1), 20280101);
  count = 0; for (const auto &bucket : restored.months()) if (bucket.key) ++count;
  assert(count == 1 && restored.months()[0].partial);

  water::LegacyMeterProfile legacy;
  legacy.select({0x001234AB, 0x4C30, 0x58, 4});
  legacy.consumption.record(1000, utc(2026, 12, 8), 2026342);
  legacy.consumption.record(1025, utc(2026, 12, 8) + 9, 2026342);
  legacy.history.record(utc(2026, 12, 8) + 9, 20261208, legacy.consumption);
  water::MeterProfile upgraded;
  assert(upgraded.migrate(legacy));
  assert(upgraded.selected == legacy.selected && upgraded.consumption.day_litres() == 25);
  assert(upgraded.history.last_epoch() == legacy.history.last_epoch());
  assert(upgraded.monthly.months()[11].litres == 25 && upgraded.monthly.months()[11].partial);
  upgraded.record(1032, utc(2026, 12, 8) + 18, 2026342, 20261208);
  assert(upgraded.consumption.day_litres() == 32 && upgraded.monthly.months()[11].litres == 32);
  assert(!upgraded.migrate(legacy));
  assert(!upgraded.select(legacy.selected));
  assert(upgraded.monthly.months()[11].litres == 32);
  assert(upgraded.select({0x001234AC, 0x4C30, 0x58, 4}));
  assert(!upgraded.monthly.initialised());
  std::cout << "Monthly boundaries, gaps, rollover, persistence and v1 migration checks passed\n";
}

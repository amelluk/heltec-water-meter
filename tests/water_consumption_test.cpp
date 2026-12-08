#include "../water_monitor.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>

static_assert(std::is_trivially_copyable<water::Consumption>::value,
              "Consumption state must support ESPHome raw-byte persistence");

int main() {
  constexpr uint32_t DAY = 2026342;  // 8 December 2026, Europe/London.
  constexpr uint32_t BEFORE_HOUR = 1796727595;  // 10:59:55 UTC/local.
  constexpr uint32_t AFTER_HOUR = 1796727604;   // 11:00:04 UTC/local.
  constexpr uint32_t BEFORE_MIDNIGHT = 1796774395;
  constexpr uint32_t AFTER_MIDNIGHT = 1796774404;

  water::Consumption usage;
  assert(!usage.has_day(DAY));
  assert(!usage.has_hour(BEFORE_HOUR));
  usage.record(1000000, 0, 0);  // No clock: do not invent a calendar baseline.
  assert(!usage.has_day(DAY));
  usage.record(1000000, BEFORE_HOUR - 20, DAY);
  assert(usage.has_day(DAY) && usage.has_hour(BEFORE_HOUR));
  assert(usage.day_litres() == 0 && usage.hour_litres() == 0);
  assert(usage.day_partial() && usage.hour_partial());
  usage.record(1000007, BEFORE_HOUR, DAY);
  assert(usage.day_litres() == 7 && usage.hour_litres() == 7);
  usage.record(1000007, BEFORE_HOUR + 1, DAY);  // Repeated meter total.
  assert(usage.day_litres() == 7 && usage.hour_litres() == 7);

  // A new hour is unknown until an actual frame arrives. Then the boundary
  // delta is assigned to that hour; the day's running total is preserved.
  assert(!usage.has_hour(AFTER_HOUR));
  usage.record(1000010, AFTER_HOUR, DAY);
  assert(usage.day_litres() == 10 && usage.hour_litres() == 3);
  assert(usage.day_partial() && !usage.hour_partial());

  // A long reception gap inside the day still has an exact cumulative delta,
  // but cannot establish a full total for an hour crossed during that gap.
  usage.record(1000100, BEFORE_MIDNIGHT, DAY);
  assert(usage.day_litres() == 100);
  assert(usage.hour_litres() == 0 && usage.hour_partial());
  assert(!usage.has_day(DAY + 1));
  usage.record(1000104, AFTER_MIDNIGHT, DAY + 1);
  assert(usage.day_litres() == 4 && usage.hour_litres() == 4);
  assert(!usage.day_partial() && !usage.hour_partial());

  // Saving/restoring an older snapshot in the same period recovers the full
  // meter delta, including consumption after the last flash write.
  unsigned char snapshot[sizeof(usage)];
  std::memcpy(snapshot, &usage, sizeof(usage));
  usage.record(1000110, AFTER_MIDNIGHT + 10, DAY + 1);
  water::Consumption restored;
  std::memcpy(&restored, snapshot, sizeof(restored));
  restored.record(1000115, AFTER_MIDNIGHT + 20, DAY + 1);
  assert(restored.day_litres() == 15 && restored.hour_litres() == 15);
  assert(!restored.day_partial() && !restored.hour_partial());

  // Missing midnight/hour boundaries must not put an entire outage's water
  // into the new period. Start from a partial zero and count subsequent usage.
  restored.record(1000200, AFTER_MIDNIGHT + 86400, DAY + 2);
  assert(restored.day_litres() == 0 && restored.hour_litres() == 0);
  assert(restored.day_partial() && restored.hour_partial());
  restored.record(1000206, AFTER_MIDNIGHT + 86410, DAY + 2);
  assert(restored.day_litres() == 6 && restored.hour_litres() == 6);

  // A meter reset/decrease never underflows into billions of litres. Keep
  // known usage, mark the period partial, and count from the new meter total.
  restored.record(3, AFTER_MIDNIGHT + 86420, DAY + 2);
  assert(restored.day_litres() == 6 && restored.hour_litres() == 6);
  restored.record(8, AFTER_MIDNIGHT + 86430, DAY + 2);
  assert(restored.day_litres() == 11 && restored.hour_litres() == 11);
  assert(restored.day_partial() && restored.hour_partial());

  // A backwards clock correction invalidates period baselines explicitly.
  restored.record(9, AFTER_MIDNIGHT + 30, DAY + 1);
  assert(restored.day_litres() == 0 && restored.hour_litres() == 0);
  assert(restored.day_partial() && restored.hour_partial());
  assert(!restored.has_day(DAY + 2));

  // UK autumn DST: the repeated 01:00 is a separate real hour, on the same
  // local day. UK spring DST: the skipped hour does not create a phantom gap.
  water::Consumption autumn;
  autumn.record(100, 1792889995, 2026298);  // 01:59:55 BST.
  autumn.record(107, 1792890004, 2026298);  // 01:00:04 GMT.
  assert(autumn.day_litres() == 7 && autumn.hour_litres() == 7);
  assert(!autumn.hour_partial());
  water::Consumption spring;
  spring.record(100, 1774745995, 2026088);  // 00:59:55 GMT.
  spring.record(105, 1774746004, 2026088);  // 02:00:04 BST.
  assert(spring.day_litres() == 5 && spring.hour_litres() == 5);
  assert(!spring.hour_partial());

  // Arithmetic stays exact beyond float's integer precision.
  water::Consumption large;
  large.record(20000000, BEFORE_HOUR - 10, DAY);
  large.record(20000001, BEFORE_HOUR, DAY);
  assert(large.day_litres() == 1 && large.hour_litres() == 1);
  std::cout << "Water consumption behaviour checks passed\n";
}

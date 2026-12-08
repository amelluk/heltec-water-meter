#include "../water_config.h"
#include "../izar_decoder.h"

#include <cassert>
#include <cstring>
#include <iostream>
#include <type_traits>
#include <vector>

static_assert(std::is_trivially_copyable<water::MeterProfile>::value,
              "Selected identity and history must be persisted together");

int main() {
  water::MeterIdentity first;
  assert(water::MeterIdentity::parse_key("4c30-001234ab-58-04", first));
  assert(first.key() == "4C30-001234AB-58-04");
  assert(first.id_text() == "001234AB");
  assert(first.manufacturer_text() == "SAP");
  auto second = first;
  ++second.id;
  auto collision = first;
  ++collision.manufacturer;
  assert(first != collision);  // An ID alone is not enough to identify a meter.
  for (const auto &bad : {"", "4C30-001234AB-58-04junk", "4C30-001234AZ-58-04",
                         "0000-001234AB-58-04", "4C30-00000000-58-04", "4C30_001234AB-58-04"}) {
    water::MeterIdentity parsed;
    assert(!water::MeterIdentity::parse_key(bad, parsed));
  }

  water::Discovery scan;
  scan.observe(first, -50, true, 100, 0);
  assert(!scan.can_select(first, 0));
  scan.start(0);
  assert(scan.scanning(0) && scan.remaining_seconds(0) == 90);
  scan.observe(first, -50, false, 0, 0);
  assert(!scan.can_select(first, 0));
  scan.observe(first, -45, true, 12345, 1000);
  assert(scan.can_select(first, 1000));
  assert(!scan.can_select(collision, 1000));
  assert(scan.meters()[0].frames == 2 && scan.meters()[0].rssi_dbm == -45);
  assert(scan.meters()[0].total_litres == 12345);
  assert(scan.scanning(89999) && !scan.scanning(90000));
  scan.observe(second, -40, true, 200, 90000);
  assert(!scan.can_select(second, 90000));
  assert(scan.can_select(first, 301000));
  assert(!scan.can_select(first, 301001));
  scan.start(400000);
  assert(!scan.can_select(first, 400000));  // Old scan results are invalidated.
  scan.observe(second, -44, true, 200, 400001);
  scan.stop();
  assert(!scan.scanning(400002) && scan.can_select(second, 400002));
  scan.observe(first, -40, true, 300, 400003);
  assert(!scan.can_select(first, 400003));

  // The scan is bounded and keeps successfully decoded candidates when faced
  // with a crowd of unsupported transmitters.
  scan.start(500000);
  scan.observe(first, -40, true, 100, 500001);
  for (uint32_t i = 0; i < 80; ++i) {
    auto unknown = first;
    unknown.id += i + 100;
    scan.observe(unknown, -80, false, 0, 500002 + i);
  }
  assert(scan.list_full() && scan.meters().size() == 32);
  assert(scan.can_select(first, 500100));

  water::MeterProfile profile;
  assert(!profile.selected.valid());  // No personal/default meter on first boot.
  assert(profile.select(first));
  profile.consumption.record(100, 1796727500, 2026342);
  profile.consumption.record(125, 1796727510, 2026342);
  profile.history.record(1796727510, 20261208, profile.consumption);
  assert(profile.consumption.day_litres() == 25);
  assert(!profile.select(first));
  assert(profile.consumption.day_litres() == 25 && profile.history.last_epoch() != 0);
  assert(!profile.select(water::MeterIdentity{}));
  unsigned char saved[sizeof(profile)];
  std::memcpy(saved, &profile, sizeof(profile));
  assert(profile.select(second));
  assert(profile.consumption.day_litres() == 0 && profile.history.last_epoch() == 0);
  water::MeterProfile restored;
  std::memcpy(&restored, saved, sizeof(restored));
  assert(restored.selected == first && restored.consumption.day_litres() == 25);
  assert(restored.history.last_epoch() == 1796727510);

  // An OTA/restart round trip keeps both counters and graph buckets. The
  // first new total continues from the saved meter baseline in the same hour.
  assert(restored.consumption.has_day(2026342));
  assert(restored.consumption.has_hour(1796727520));
  assert(restored.consumption.hour_litres() == 25);
  restored.consumption.record(132, 1796727520, 2026342);
  restored.history.record(1796727520, 20261208, restored.consumption);
  assert(restored.consumption.day_litres() == 32);
  assert(restored.consumption.hour_litres() == 32);
  assert(restored.history.hours()[(1796727520 / 3600) % 48].litres == 32);

  // A selection switch clears live values while keeping sequence numbers
  // monotonic within the same physical boot.
  water::Monitor monitor;
  monitor.record(10, 123, 20, 8.5, -40, 1796727500);
  monitor.published(10, 120000);
  const auto sequence = monitor.next_publish_sequence();
  const auto rx_sequence = monitor.rx_sequence();
  monitor.clear_reading();
  assert(!monitor.has_reading() && monitor.total_litres() == 0);
  assert(monitor.next_publish_sequence() == sequence && monitor.rx_sequence() == rx_sequence);
  assert(monitor.should_publish(20, 120000, 300000));
  monitor.record(30, 456, 50, 9.0, -50, 1796727501);
  assert(monitor.rx_sequence() == rx_sequence + 1);

  // Reproduce a real supported frame, including the correct little-endian ID.
  const char *hex = "1944304c079590215804a2111d001342d5416a9a6bbcdd86d429";
  std::vector<uint8_t> frame;
  for (size_t i = 0; i < std::strlen(hex); i += 2) {
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    frame.push_back((digit(hex[i]) << 4) | digit(hex[i + 1]));
  }
  izar::Reading reading;
  assert(izar::decode(frame, reading));
  assert(reading.meter_id == 0x21909507);
  for (size_t length = 0; length < 26; ++length) {
    auto truncated = std::vector<uint8_t>(frame.begin(), frame.begin() + length);
    if (length) truncated[0] = length - 1;
    assert(!izar::decode(truncated, reading));
  }
  frame[2] = 0;
  assert(!izar::decode(frame, reading));
  std::cout << "Water configuration and decoder checks passed\n";
}

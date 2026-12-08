#include "../water_monitor.h"

#include <cassert>
#include <cstring>
#include <iostream>

constexpr uint64_t STALE = 120000;
constexpr uint64_t HEARTBEAT = 300000;

int main() {
  water::Monitor monitor;
  assert(!monitor.has_reading());
  assert(std::strcmp(monitor.status(0, STALE), "waiting") == 0);
  assert(!monitor.fresh(0, STALE));
  assert(monitor.should_publish(0, STALE, HEARTBEAT));
  monitor.published(0, STALE);
  assert(!monitor.should_publish(1, STALE, HEARTBEAT));
  assert(monitor.should_publish(HEARTBEAT, STALE, HEARTBEAT));

  // First reception, including a legitimate zero counter at uptime zero.
  monitor.record(0, 0, 0, 8.5f, -40);
  assert(monitor.has_reading());
  assert(monitor.received_at() == 0);  // Unsynchronised clock stays unknown.
  assert(monitor.should_publish(0, STALE, HEARTBEAT));
  monitor.published(0, STALE);

  // Frequent identical frames and changing RSSI must not reset the heartbeat.
  for (uint64_t now = 9000; now < HEARTBEAT; now += 9000) {
    monitor.record(now, 0, 0, 8.5f, -35, 1796691600);
    assert(!monitor.should_publish(now, STALE, HEARTBEAT));
  }
  assert(monitor.should_publish(HEARTBEAT, STALE, HEARTBEAT));
  monitor.published(HEARTBEAT, STALE);

  // Changes use integer litres, even beyond float's exact integer range.
  monitor.record(301000, 20000000, 123, 8.5f, -36, 1796691601);
  assert(monitor.should_publish(301000, STALE, HEARTBEAT));
  const auto next = monitor.next_publish_sequence();
  // A failed transport send does not call published(): it stays due for retry.
  assert(monitor.should_publish(302000, STALE, HEARTBEAT));
  assert(monitor.next_publish_sequence() == next);
  monitor.published(302000, STALE);
  monitor.record(303000, 20000001, 123, 8.5f, -36, 1796691603);
  assert(monitor.should_publish(303000, STALE, HEARTBEAT));
  monitor.published(303000, STALE);
  assert(monitor.next_publish_sequence() == next + 2);

  // Staleness transitions publish independently of the heartbeat and frames.
  assert(monitor.fresh(422999, STALE));
  assert(!monitor.should_publish(422999, STALE, HEARTBEAT));
  assert(!monitor.fresh(423000, STALE));
  assert(std::strcmp(monitor.status(423000, STALE), "stale") == 0);
  assert(monitor.age_seconds(423000) == 120);
  assert(monitor.should_publish(423000, STALE, HEARTBEAT));
  monitor.published(423000, STALE);
  assert(!monitor.should_publish(423001, STALE, HEARTBEAT));
  assert(monitor.should_publish(723000, STALE, HEARTBEAT));
  monitor.record(724000, 20000001, 123, 8.5f, -36, 1796692024);
  assert(monitor.should_publish(724000, STALE, HEARTBEAT));
  monitor.published(724000, STALE);

  // Reconnect publishes immediately, including a short disconnect with no
  // reception or heartbeat in between. Offline readings replace older values.
  monitor.connected();
  assert(monitor.should_publish(724001, STALE, HEARTBEAT));
  monitor.published(724001, STALE);
  assert(!monitor.should_publish(724002, STALE, HEARTBEAT));
  monitor.record(725000, 20000002, 123, 8.5f, -35, 1796692025);
  monitor.record(726000, 20000003, 123, 8.5f, -34, 1796692026);
  monitor.connected();
  assert(monitor.total_litres() == 20000003);
  assert(monitor.received_at() == 1796692026);
  assert(monitor.should_publish(726001, STALE, HEARTBEAT));
  monitor.published(726001, STALE);

  // Monthly rollover and battery changes must not wait for total consumption.
  monitor.record(727000, 20000003, 456, 8.5f, -34);
  assert(monitor.should_publish(727000, STALE, HEARTBEAT));
  monitor.published(727000, STALE);
  monitor.record(728000, 20000003, 456, 8.0f, -34);
  assert(monitor.should_publish(728000, STALE, HEARTBEAT));

  // Cross the 32-bit millis rollover without resetting age or freshness.
  const uint64_t rollover = 1ULL << 32;
  monitor.record(rollover - 5000, 42, 10, 8.0f, -34);
  monitor.published(rollover - 5000, STALE);
  assert(monitor.age_seconds(rollover + 5000) == 10);
  assert(monitor.fresh(rollover + 5000, STALE));
  assert(!monitor.should_publish(rollover + 5000, STALE, HEARTBEAT));
  assert(!monitor.fresh(rollover + STALE - 5000, STALE));

  // A restart must not present zero or a saved reading as a fresh reception.
  water::Monitor restarted;
  assert(!restarted.has_reading());
  assert(restarted.rx_sequence() == 0);
  assert(restarted.next_publish_sequence() == 1);
  assert(std::strcmp(restarted.status(0, STALE), "waiting") == 0);
  std::cout << "Water monitor behaviour checks passed\n";
}

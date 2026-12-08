#pragma once

#include <cstdint>
#ifdef ESP_PLATFORM
#include "esp_timer.h"
#endif

namespace water {

// Calendar-period counters derived from exact integer meter totals. This type
// has no pointers and can be restored as an ESPHome global. On a normal
// boundary the first delta is assigned to the period in which it is received
// (so allocation is approximate by one reception interval). If a boundary is
// crossed during a long gap, discard the ambiguous delta and mark that period
// partial instead of assigning potentially hours of usage to the wrong hour.
class Consumption {
 public:
  void record(uint32_t total_litres, uint32_t epoch, uint32_t local_day_key,
              uint32_t max_boundary_gap_s = 120) {
    if (epoch == 0 || local_day_key == 0) return;
    const uint32_t hour_key = epoch / 3600;
    if (!initialised_ || epoch < last_epoch_) {
      initialised_ = true;
      day_litres_ = hour_litres_ = 0;
      day_partial_ = hour_partial_ = true;
    } else {
      const bool reset = total_litres < last_total_;
      const uint64_t delta = reset ? 0 : total_litres - last_total_;
      const bool gap = epoch - last_epoch_ > max_boundary_gap_s;
      const bool new_day = local_day_key != day_key_;
      const bool new_hour = hour_key != hour_key_;
      if (new_day) {
        day_litres_ = 0;
        day_partial_ = gap;
      }
      if (new_hour) {
        hour_litres_ = 0;
        hour_partial_ = gap;
      }
      if (reset) day_partial_ = hour_partial_ = true;
      if (!new_day || !gap) day_litres_ += delta;
      if (!new_hour || !gap) hour_litres_ += delta;
    }
    last_total_ = total_litres;
    last_epoch_ = epoch;
    day_key_ = local_day_key;
    hour_key_ = hour_key;
  }

  struct SavedState {
    uint64_t day_litres, hour_litres;
    uint32_t last_total, last_epoch, day_key, hour_key;
    bool initialised, day_partial, hour_partial;
  };
  SavedState saved_state() const {
    return {day_litres_, hour_litres_, last_total_, last_epoch_, day_key_, hour_key_, initialised_, day_partial_, hour_partial_};
  }
  void restore_state(const SavedState &s) {
    day_litres_ = s.day_litres; hour_litres_ = s.hour_litres;
    last_total_ = s.last_total; last_epoch_ = s.last_epoch;
    day_key_ = s.day_key; hour_key_ = s.hour_key;
    initialised_ = s.initialised; day_partial_ = s.day_partial; hour_partial_ = s.hour_partial;
  }

  bool has_day(uint32_t local_day_key) const {
    return initialised_ && local_day_key != 0 && local_day_key == day_key_;
  }
  bool has_hour(uint32_t epoch) const {
    return initialised_ && epoch != 0 && epoch / 3600 == hour_key_;
  }
  uint64_t day_litres() const { return day_litres_; }
  uint64_t hour_litres() const { return hour_litres_; }
  bool day_partial() const { return day_partial_; }
  bool hour_partial() const { return hour_partial_; }

 private:
  uint64_t day_litres_{0};
  uint64_t hour_litres_{0};
  uint32_t last_total_{0};
  uint32_t last_epoch_{0};
  uint32_t day_key_{0};
  uint32_t hour_key_{0};
  bool initialised_{false};
  bool day_partial_{true};
  bool hour_partial_{true};
};

// Uses monotonic 64-bit milliseconds, independent of wall-clock sync and the
// 32-bit millis() rollover. RAM only: a restart begins with unknown readings.
class Monitor {
 public:
  void record(uint64_t now_ms, uint32_t total_litres,
              uint32_t last_month_litres, float battery_years, int rssi_dbm,
              uint32_t received_at = 0) {
    has_reading_ = true;
    last_rx_ms_ = now_ms;
    total_litres_ = total_litres;
    last_month_litres_ = last_month_litres;
    battery_years_ = battery_years;
    rssi_dbm_ = rssi_dbm;
    received_at_ = received_at;
    ++rx_sequence_;
  }

  bool has_reading() const { return has_reading_; }
  // Start a new meter's live readings without reusing MQTT sequence numbers
  // within the same boot. The next publish reports waiting for the new meter.
  void clear_reading() {
    has_reading_ = false;
    last_rx_ms_ = 0;
    total_litres_ = last_month_litres_ = received_at_ = 0;
    battery_years_ = 0;
    rssi_dbm_ = 0;
    reconnect_pending_ = true;
  }
  uint64_t age_seconds(uint64_t now_ms) const {
    return (now_ms - last_rx_ms_) / 1000;
  }
  bool fresh(uint64_t now_ms, uint64_t stale_after_ms) const {
    return has_reading_ && now_ms - last_rx_ms_ < stale_after_ms;
  }
  const char *status(uint64_t now_ms, uint64_t stale_after_ms) const {
    if (!has_reading_) return "waiting";
    return fresh(now_ms, stale_after_ms) ? "fresh" : "stale";
  }

  // Connection callbacks also catch outages shorter than the polling interval.
  void connected() { reconnect_pending_ = true; }

  bool should_publish(uint64_t now_ms, uint64_t stale_after_ms,
                      uint64_t heartbeat_ms) const {
    if (!published_ || reconnect_pending_) return true;
    if (has_reading_ != reported_has_reading_) return true;
    if (fresh(now_ms, stale_after_ms) != reported_fresh_) return true;
    if (has_reading_ && (total_litres_ != reported_total_litres_ ||
                        last_month_litres_ != reported_last_month_litres_ ||
                        battery_years_ != reported_battery_years_)) return true;
    return now_ms - last_publish_ms_ >= heartbeat_ms;
  }

  // Call only after MQTT accepts the publish. Failures remain due for retry.
  void published(uint64_t now_ms, uint64_t stale_after_ms) {
    published_ = true;
    reconnect_pending_ = false;
    reported_has_reading_ = has_reading_;
    reported_fresh_ = fresh(now_ms, stale_after_ms);
    reported_total_litres_ = total_litres_;
    reported_last_month_litres_ = last_month_litres_;
    reported_battery_years_ = battery_years_;
    last_publish_ms_ = now_ms;
    ++publish_sequence_;
  }

  uint32_t total_litres() const { return total_litres_; }
  uint32_t last_month_litres() const { return last_month_litres_; }
  float battery_years() const { return battery_years_; }
  int rssi_dbm() const { return rssi_dbm_; }
  uint32_t received_at() const { return received_at_; }
  uint32_t rx_sequence() const { return rx_sequence_; }
  uint32_t next_publish_sequence() const { return publish_sequence_ + 1; }

 private:
  bool has_reading_{false};
  bool published_{false};
  bool reconnect_pending_{false};
  bool reported_has_reading_{false};
  bool reported_fresh_{false};
  uint64_t last_rx_ms_{0};
  uint64_t last_publish_ms_{0};
  uint32_t total_litres_{0};
  uint32_t last_month_litres_{0};
  float battery_years_{0};
  int rssi_dbm_{0};
  uint32_t received_at_{0};
  uint32_t rx_sequence_{0};
  uint32_t publish_sequence_{0};
  uint32_t reported_total_litres_{0};
  uint32_t reported_last_month_litres_{0};
  float reported_battery_years_{0};
};

}  // namespace water

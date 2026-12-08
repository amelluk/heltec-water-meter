#pragma once

#include <array>
#include <cstdint>
#include "water_monitor.h"

namespace water {

struct HistoryBucket {
  uint64_t litres{0};
  uint32_t key{0};  // UTC hour number, or local YYYYMMDD for a day.
  bool partial{false};
};

// Bounded, pointer-free storage suitable for an ESPHome restoring global.
// Keep extra buckets so month/year and DST boundaries do not shorten the UI.
class History {
 public:
  void record(uint32_t epoch, uint32_t date_key, const Consumption &usage,
              uint32_t max_boundary_gap_s = 120) {
    if (epoch == 0 || date_key == 0) return;
    if (last_epoch_ != 0 && epoch < last_epoch_) {
      // Discard history assigned using a clock that has jumped into the future.
      *this = History();
    }
    const uint32_t hour = epoch / 3600;
    if (last_epoch_ != 0 && epoch - last_epoch_ > max_boundary_gap_s) {
      auto &previous_hour = hours_[(last_epoch_ / 3600) % hours_.size()];
      if (hour != last_epoch_ / 3600 && previous_hour.key == last_epoch_ / 3600)
        previous_hour.partial = true;
      if (date_key != last_date_key_) {
        for (auto &day : days_)
          if (day.key == last_date_key_) day.partial = true;
      }
    }
    hours_[hour % hours_.size()] = {usage.hour_litres(), hour, usage.hour_partial()};
    HistoryBucket *day = nullptr;
    for (auto &candidate : days_)
      if (candidate.key == date_key) day = &candidate;
    if (day == nullptr) {
      day = &days_[next_day_];
      next_day_ = (next_day_ + 1) % days_.size();
    }
    *day = {usage.day_litres(), date_key, usage.day_partial()};
    last_epoch_ = epoch;
    last_date_key_ = date_key;
  }

  uint8_t next_day() const { return next_day_; }
  void restore_state(const std::array<HistoryBucket, 48> &hours,
                     const std::array<HistoryBucket, 14> &days,
                     uint32_t epoch, uint32_t date, uint8_t next_day) {
    hours_ = hours; days_ = days; last_epoch_ = epoch; last_date_key_ = date; next_day_ = next_day;
  }

  const std::array<HistoryBucket, 48> &hours() const { return hours_; }
  const std::array<HistoryBucket, 14> &days() const { return days_; }
  uint32_t last_epoch() const { return last_epoch_; }
  uint32_t last_date_key() const { return last_date_key_; }

 private:
  std::array<HistoryBucket, 48> hours_{};
  std::array<HistoryBucket, 14> days_{};
  uint32_t last_epoch_{0};
  uint32_t last_date_key_{0};
  uint8_t next_day_{0};
};

}  // namespace water

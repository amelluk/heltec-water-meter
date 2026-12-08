#pragma once

#include "water_history.h"

namespace water {

inline bool month_key_valid(uint32_t key) {
  return key / 100 >= 2020 && key / 100 <= 2099 && key % 100 >= 1 && key % 100 <= 12;
}
inline size_t month_slot(uint32_t key) { return (key % 100 - 1) % 12; }

// Separate from the v1 daily/hourly types so their on-flash layout stays intact.
class MonthlyHistory {
 public:
  void record(uint32_t total, uint32_t epoch, uint32_t date, uint32_t max_gap_s = 120) {
    const uint32_t month = date / 100;
    if (!epoch || !month_key_valid(month)) return;
    if (initialised_ && epoch < last_epoch_) *this = MonthlyHistory();
    const auto serial = [](uint32_t key) { return (key / 100) * 12 + key % 100 - 1; };
    for (auto &old : months_) if (old.key && serial(month) - serial(old.key) >= 12) old = {};
    auto &bucket = months_[month_slot(month)];
    if (!initialised_) {
      bucket = {0, month, true};
      initialised_ = true;
    } else {
      const bool gap = epoch - last_epoch_ > max_gap_s;
      const bool changed = month != last_month_;
      const bool reset = total < last_total_;
      if (changed) {
        auto &previous = months_[month_slot(last_month_)];
        if (gap && previous.key == last_month_) previous.partial = true;
        bucket = {0, month, gap};
      }
      if (reset) bucket.partial = true;
      if (!reset && (!changed || !gap)) bucket.litres += total - last_total_;
    }
    last_total_ = total; last_epoch_ = epoch; last_month_ = month;
  }

  void migrate(const Consumption &usage, const History &history) {
    *this = MonthlyHistory();
    const auto state = usage.saved_state();
    if (!state.initialised || !history.last_date_key()) return;
    last_total_ = state.last_total; last_epoch_ = state.last_epoch;
    last_month_ = history.last_date_key() / 100; initialised_ = true;
    for (const auto &day : history.days()) {
      if (!day.key) continue;
      const auto key = day.key / 100;
      auto &bucket = months_[month_slot(key)];
      if (bucket.key != key) bucket = {0, key, true};
      bucket.litres += day.litres;
    }
    // The retained daily ring is not a complete monthly archive. Mark every
    // seeded month partial, including zero usage, without inventing old months.
    auto &current = months_[month_slot(last_month_)];
    if (current.key != last_month_) current = {state.day_litres, last_month_, true};
  }

  const std::array<HistoryBucket, 12> &months() const { return months_; }
  bool initialised() const { return initialised_; }
  uint32_t last_total() const { return last_total_; }
  uint32_t last_epoch() const { return last_epoch_; }
  uint32_t last_month() const { return last_month_; }
  void restore_state(const std::array<HistoryBucket, 12> &months, uint32_t total, uint32_t epoch, uint32_t month, bool initialised) {
    months_ = months; last_total_ = total; last_epoch_ = epoch; last_month_ = month; initialised_ = initialised;
  }

 private:
  std::array<HistoryBucket, 12> months_{};
  uint32_t last_total_{0}, last_epoch_{0}, last_month_{0};
  bool initialised_{false};
};
}  // namespace water

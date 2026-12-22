#pragma once

#include <chrono>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>

namespace umbra::server {

/**
 * A cap on calls to a paid API, so a free allowance is never exceeded.
 *
 * Counts calls per UTC calendar month and per UTC day; the day's share is the
 * monthly limit spread over the month's days, so a burst (a failing upstream
 * retried, a restart loop) can use at most one day's share. The counts are
 * saved to a small text file after every call, so restarting the server does
 * not reset them. Thread-safe.
 */
class RequestBudget {
 public:
  using NowFn = std::function<std::chrono::system_clock::time_point()>;

  /// Reads `file` if it exists. Throws std::runtime_error if it is unreadable or malformed.
  RequestBudget(std::filesystem::path file, int monthly_limit, NowFn now = std::chrono::system_clock::now);

  /// Record one call and return true, or return false (recording nothing) if this
  /// month's or today's share is used up or the count cannot be saved.
  [[nodiscard]] bool try_spend();

  [[nodiscard]] int used_this_month() const;
  [[nodiscard]] int monthly_limit() const { return monthly_limit_; }
  /// Calls allowed per day this month: the monthly limit over the month's days, rounded up.
  [[nodiscard]] int daily_limit() const;

 private:
  void roll_over(const std::string& month, const std::string& day);  // caller holds mutex_
  void save() const;                                                  // caller holds mutex_

  std::filesystem::path file_;
  int monthly_limit_;
  NowFn now_;

  mutable std::mutex mutex_;
  std::string month_;  ///< "2026-12"
  int month_count_ = 0;
  std::string day_;  ///< "2026-12-22"
  int day_count_ = 0;
};

}  // namespace umbra::server

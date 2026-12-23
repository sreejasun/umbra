#include "server/request_budget.hpp"

#include <format>
#include <fstream>
#include <stdexcept>
#include <utility>

namespace umbra::server {
namespace {

std::chrono::year_month_day utc_date(std::chrono::system_clock::time_point t) {
  return std::chrono::year_month_day{std::chrono::floor<std::chrono::days>(t)};
}

std::string month_key(const std::chrono::year_month_day& d) {
  return std::format("{:04}-{:02}", static_cast<int>(d.year()), static_cast<unsigned>(d.month()));
}

std::string day_key(const std::chrono::year_month_day& d) {
  return std::format("{}-{:02}", month_key(d), static_cast<unsigned>(d.day()));
}

/// The monthly limit spread over the days of `d`'s month, rounded up.
int share_per_day(int monthly_limit, const std::chrono::year_month_day& d) {
  const auto days = static_cast<int>(static_cast<unsigned>((d.year() / d.month() / std::chrono::last).day()));
  return (monthly_limit + days - 1) / days;
}

}  // namespace

RequestBudget::RequestBudget(std::filesystem::path file, int monthly_limit, NowFn now)
    : file_(std::move(file)), monthly_limit_(monthly_limit), now_(std::move(now)) {
  if (monthly_limit_ < 0) throw std::invalid_argument("RequestBudget: negative limit");
  std::ifstream in(file_);
  if (!in) return;  // first run
  // Format: "<month> <month count> <day> <day count>", e.g. "2026-12 37 2026-12-22 5"
  if (!(in >> month_ >> month_count_ >> day_ >> day_count_) || month_count_ < 0 || day_count_ < 0) {
    throw std::runtime_error("unreadable request count in " + file_.string());
  }
}

void RequestBudget::roll_over(const std::string& month, const std::string& day) {
  if (month != month_) {
    month_ = month;
    month_count_ = 0;
  }
  if (day != day_) {
    day_ = day;
    day_count_ = 0;
  }
}

void RequestBudget::save() const {
  // Write a temporary file and rename it over the old one, so a crash never leaves half a count.
  std::filesystem::path tmp = file_;
  tmp += ".tmp";
  {
    std::ofstream out(tmp, std::ios::trunc);
    out << month_ << ' ' << month_count_ << ' ' << day_ << ' ' << day_count_ << '\n';
    if (!out.flush()) throw std::runtime_error("cannot write " + tmp.string());
  }
  std::filesystem::rename(tmp, file_);
}

bool RequestBudget::try_spend() {
  const auto today = utc_date(now_());
  const std::lock_guard lock(mutex_);
  roll_over(month_key(today), day_key(today));
  if (month_count_ >= monthly_limit_ || day_count_ >= share_per_day(monthly_limit_, today)) return false;
  ++month_count_;
  ++day_count_;
  try {
    save();
  } catch (const std::exception&) {
    // A call we cannot record could go over the allowance unnoticed after a restart: refuse it.
    --month_count_;
    --day_count_;
    return false;
  }
  return true;
}

int RequestBudget::used_this_month() const {
  const std::lock_guard lock(mutex_);
  return month_ == month_key(utc_date(now_())) ? month_count_ : 0;
}

int RequestBudget::daily_limit() const { return share_per_day(monthly_limit_, utc_date(now_())); }

}  // namespace umbra::server

#include "server/request_budget.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

using umbra::server::RequestBudget;
using namespace std::chrono;
namespace fs = std::filesystem;

/// A fake clock the test moves by hand.
struct FakeClock {
  system_clock::time_point now = sys_days{year{2026} / December / 22} + hours{17};
  [[nodiscard]] RequestBudget::NowFn fn() {
    return [this] { return now; };
  }
};

class RequestBudgetTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    file_ = fs::temp_directory_path() / (std::string("umbra-budget-") + info->name() + ".txt");
    fs::remove(file_);
  }
  void TearDown() override { fs::remove(file_); }

  fs::path file_;
  FakeClock clock_;
};

int spend_all(RequestBudget& budget) {
  int n = 0;
  while (budget.try_spend()) ++n;
  return n;
}

TEST_F(RequestBudgetTest, SpreadsTheMonthlyLimitOverTheDays) {
  RequestBudget budget(file_, 62, clock_.fn());  // December: 31 days -> 2 a day
  EXPECT_EQ(budget.daily_limit(), 2);
  EXPECT_EQ(spend_all(budget), 2);
  clock_.now += days{1};
  EXPECT_EQ(spend_all(budget), 2);
  EXPECT_EQ(budget.used_this_month(), 4);
}

TEST_F(RequestBudgetTest, RoundsTheDailyShareUp) {
  RequestBudget budget(file_, 4000, clock_.fn());
  EXPECT_EQ(budget.daily_limit(), 130);  // 4000 / 31 = 129.03; a 15-minute refresh needs 96 a day
}

TEST_F(RequestBudgetTest, StopsAtTheMonthlyLimit) {
  RequestBudget budget(file_, 40, clock_.fn());  // 2 a day in December
  int spent = 0;
  for (int day = 1; day <= 31; ++day) {
    clock_.now = sys_days{year{2026} / December / day};
    spent += spend_all(budget);
  }
  EXPECT_EQ(spent, 40);
  EXPECT_EQ(budget.used_this_month(), 40);

  clock_.now += days{1};  // January: a new month starts from zero
  EXPECT_EQ(budget.used_this_month(), 0);
  EXPECT_TRUE(budget.try_spend());
}

TEST_F(RequestBudgetTest, SurvivesARestart) {
  {
    RequestBudget budget(file_, 62, clock_.fn());
    EXPECT_EQ(spend_all(budget), 2);
  }
  RequestBudget restarted(file_, 62, clock_.fn());
  EXPECT_EQ(restarted.used_this_month(), 2);
  EXPECT_FALSE(restarted.try_spend());  // today's share was used before the restart
}

TEST_F(RequestBudgetTest, ZeroAllowsNothing) {
  RequestBudget budget(file_, 0, clock_.fn());
  EXPECT_FALSE(budget.try_spend());
}

TEST_F(RequestBudgetTest, RejectsACorruptFile) {
  std::ofstream(file_) << "not a count";
  EXPECT_THROW(RequestBudget(file_, 100, clock_.fn()), std::runtime_error);
}

TEST_F(RequestBudgetTest, RefusesWhenTheCountCannotBeSaved) {
  RequestBudget budget(fs::temp_directory_path() / "umbra-no-such-dir" / "usage.txt", 100, clock_.fn());
  EXPECT_FALSE(budget.try_spend());
  EXPECT_EQ(budget.used_this_month(), 0);
}

}  // namespace

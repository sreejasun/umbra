#include <gtest/gtest.h>

#include <fstream>
#include <sstream>
#include <stdexcept>

#include "offline/offline_engine.hpp"

namespace umbra::offline {
namespace {

using server::json;

std::string fixture(const char* name) {
  std::ifstream in(std::string(UMBRA_TEST_DATA_DIR) + "/" + name);
  std::stringstream buffer;
  buffer << in.rdbuf();
  return buffer.str();
}

json body(const OfflineEngine::Response& r) { return json::parse(r.body); }

class OfflineEngineTest : public ::testing::Test {
 protected:
  void SetUp() override {
    engine_.add("drive", fixture("mini_city.osm.json"));
    engine_.add("places", fixture("mini_places.json"));
    engine_.add("campus", fixture("mini_campus.json"));
    engine_.add("walk", fixture("mini_walk.osm.json"));
    engine_.add("shade", fixture("mini_shade.json"));
    engine_.add("water", fixture("mini_water.json"));
    engine_.finish({"Mini City", "America/Phoenix"});
  }

  OfflineEngine engine_;
};

constexpr const char* kTrip = R"({"from": "33.4000,-111.9400", "to": "33.4010,-111.9380", "time": 1797881400})";

TEST_F(OfflineEngineTest, AnswersInfoLikeTheServer) {
  const auto r = engine_.request("/api/info", "{}");
  ASSERT_EQ(r.status, 200);
  const json info = body(r);
  EXPECT_EQ(info["region"]["name"], "Mini City");
  EXPECT_EQ(info["region"]["timezone"], "America/Phoenix");
  EXPECT_FALSE(info["walking"].is_null());
  EXPECT_EQ(info["engine"], "device");
  EXPECT_FALSE(info["features"]["weather"]) << "no live data offline";
}

TEST_F(OfflineEngineTest, PlansDrivesAndShadeAwareWalks) {
  const auto drive = engine_.request("/api/route", kTrip);
  ASSERT_EQ(drive.status, 200) << drive.body;
  EXPECT_TRUE(body(drive)["found"]);

  const auto walk = engine_.request("/api/walk", R"({"from": "33.4000,-111.9400", "to": "33.4010,-111.9380",
                                                     "shade": "max", "explored": false, "time": 1797881400})");
  ASSERT_EQ(walk.status, 200) << walk.body;
  const json w = body(walk);
  EXPECT_TRUE(w["found"]);
  EXPECT_EQ(w["mode"], "walk");
  EXPECT_TRUE(w["weather"].is_null());
  EXPECT_TRUE(w["surfaceHeat"].is_null()) << "pavement heat needs live weather";
  EXPECT_GT(w["preferred"]["summary"]["distanceM"].get<double>(), 100.0);

  EXPECT_EQ(engine_.request("/api/shadows", R"({"bbox": "33.39,-111.95,33.41,-111.93", "time": 1797881400})").status,
            200);
  EXPECT_EQ(engine_.request("/api/search", R"({"q": "main", "limit": 5})").status, 200);
}

TEST_F(OfflineEngineTest, AcceptsNumbersAndBooleansAsParameters) {
  const auto r = engine_.request("/api/route", R"({"from": "33.4000,-111.9400", "to": "33.4010,-111.9380",
                                                   "explored": false, "alternatives": true, "time": 1797881400})");
  ASSERT_EQ(r.status, 200) << r.body;
  EXPECT_TRUE(body(r)["explored"].empty()) << "explored=false arrived as a boolean";
}

TEST_F(OfflineEngineTest, MapsErrorsToTheServersStatusCodes) {
  EXPECT_EQ(engine_.request("/api/route", R"({"to": "33.4,-111.94"})").status, 400);
  EXPECT_EQ(engine_.request("/api/route", R"({"from": "here", "to": "33.4,-111.94"})").status, 400);
  EXPECT_EQ(engine_.request("/api/route", "[1, 2]").status, 400);
  EXPECT_EQ(engine_.request("/api/route", "not json").status, 400);
  EXPECT_EQ(engine_.request("/api/route", R"({"from": ["33.4,-111.94"]})").status, 400);
  EXPECT_EQ(engine_.request("/api/me", "{}").status, 404) << "accounts need the server";
  EXPECT_EQ(engine_.request("/api/weather", "{}").status, 422) << "no live weather offline";
  const auto far = engine_.request("/api/route", R"({"from": "40.0,-100.0", "to": "33.4,-111.94"})");
  EXPECT_EQ(far.status, 422);
  EXPECT_TRUE(body(far).contains("error"));
}

TEST(OfflineEngine, NeedsTheRoadNetwork) {
  OfflineEngine engine;
  EXPECT_EQ(engine.request("/api/info", "{}").status, 503);
  EXPECT_THROW(engine.add("secrets", "{}"), std::invalid_argument);
  EXPECT_THROW(engine.add("drive", "{"), MapLoadError);
  EXPECT_THROW(engine.finish({"x", "UTC"}), std::invalid_argument);

  engine.add("drive", fixture("mini_city.osm.json"));  // walking files are optional
  engine.finish({"x", "UTC"});
  EXPECT_TRUE(body(engine.request("/api/info", "{}"))["walking"].is_null());
  EXPECT_EQ(engine.request("/api/walk", kTrip).status, 422);
}

}  // namespace
}  // namespace umbra::offline

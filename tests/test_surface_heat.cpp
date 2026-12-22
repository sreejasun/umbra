#include <gtest/gtest.h>

#include "umbra/surface_heat.hpp"

namespace umbra {
namespace {

/// A 109 F (42.8 C) Phoenix afternoon with 950 W/m^2 of sunshine.
constexpr SurfaceHeatInput kSummerAfternoon{42.8, 950.0};

TEST(SurfaceClassify, UsesTheSurfaceTagFirst) {
  EXPECT_EQ(classify_surface("asphalt", "footway", ""), Surface::kAsphalt);
  EXPECT_EQ(classify_surface("concrete", "residential", ""), Surface::kConcrete);
  EXPECT_EQ(classify_surface("concrete:plates", "footway", ""), Surface::kConcrete);
  EXPECT_EQ(classify_surface("paved", "footway", ""), Surface::kConcrete);
  EXPECT_EQ(classify_surface("paving_stones", "pedestrian", ""), Surface::kPavers);
  EXPECT_EQ(classify_surface("brick", "footway", ""), Surface::kPavers);
  EXPECT_EQ(classify_surface("gravel", "path", ""), Surface::kUnpaved);
  EXPECT_EQ(classify_surface("dirt", "path", ""), Surface::kUnpaved);
  EXPECT_EQ(classify_surface("grass", "footway", ""), Surface::kVegetated);
  EXPECT_EQ(classify_surface("wood", "footway", ""), Surface::kWood);
}

TEST(SurfaceClassify, FallsBackToTheWayType) {
  EXPECT_EQ(classify_surface("", "footway", "sidewalk"), Surface::kConcrete);
  EXPECT_EQ(classify_surface("", "footway", "crossing"), Surface::kAsphalt);
  EXPECT_EQ(classify_surface("", "steps", ""), Surface::kConcrete);
  EXPECT_EQ(classify_surface("", "pedestrian", ""), Surface::kConcrete);
  EXPECT_EQ(classify_surface("", "service", ""), Surface::kAsphalt);
  EXPECT_EQ(classify_surface("", "residential", ""), Surface::kAsphalt);
  EXPECT_EQ(classify_surface("", "cycleway", ""), Surface::kAsphalt);
  EXPECT_EQ(classify_surface("", "track", ""), Surface::kUnpaved);
  EXPECT_EQ(classify_surface("something_odd", "footway", ""), Surface::kConcrete) << "unknown tag: way default";
}

TEST(SurfaceFlags, RoundTripWithoutTouchingOtherFlags) {
  for (Surface s : {Surface::kConcrete, Surface::kAsphalt, Surface::kPavers, Surface::kUnpaved,
                    Surface::kVegetated, Surface::kWood}) {
    Edge e;
    e.flags = static_cast<std::uint8_t>(surface_flags(s) | kEdgeCovered | kEdgeStairs | kEdgeLit | kEdgeUnlit);
    EXPECT_EQ(edge_surface(e), s);
    EXPECT_TRUE(e.covered() && e.has(kEdgeStairs) && e.has(kEdgeLit) && e.has(kEdgeUnlit));
  }
}

TEST(SurfaceTemperature, MatchesTheDocumentedModel) {
  // T = T_air + k * a * G / 25
  EXPECT_NEAR(surface_temperature_c(Surface::kAsphalt, kSummerAfternoon, false), 42.8 + 0.92 * 38.0, 1e-9);
  EXPECT_NEAR(surface_temperature_c(Surface::kConcrete, kSummerAfternoon, false), 42.8 + 0.65 * 38.0, 1e-9);
  // About 172 F and 154 F, as the header says.
  EXPECT_NEAR(surface_temperature_c(Surface::kAsphalt, kSummerAfternoon, false) * 9 / 5 + 32, 172.0, 0.5);
  EXPECT_NEAR(surface_temperature_c(Surface::kConcrete, kSummerAfternoon, false) * 9 / 5 + 32, 154.0, 0.5);
}

TEST(SurfaceTemperature, ShadeAndGrassKeepPawsSafe) {
  for (Surface s : {Surface::kAsphalt, Surface::kConcrete, Surface::kPavers}) {
    EXPECT_GT(surface_temperature_c(s, kSummerAfternoon, false), kHotSurfaceC) << static_cast<int>(s);
    EXPECT_LT(surface_temperature_c(s, kSummerAfternoon, true), kHotSurfaceC) << static_cast<int>(s);
  }
  EXPECT_LT(surface_temperature_c(Surface::kVegetated, kSummerAfternoon, false), kHotSurfaceC);
  // Without sunshine the surface is at air temperature.
  EXPECT_DOUBLE_EQ(surface_temperature_c(Surface::kAsphalt, {30.0, 0.0}, false), 30.0);
}

TEST(SurfaceTemperature, PavementRemembersEarlierSun) {
  EXPECT_DOUBLE_EQ(effective_irradiance(800, 0, 0), 800);
  EXPECT_DOUBLE_EQ(effective_irradiance(0, 800, 0), 0.6 * 800);
  EXPECT_DOUBLE_EQ(effective_irradiance(0, 0, 800), 0.35 * 800);
  EXPECT_DOUBLE_EQ(effective_irradiance(100, 800, 900), 0.6 * 800);
  EXPECT_DOUBLE_EQ(effective_irradiance(-5, -5, -5), 0.0);
}

}  // namespace
}  // namespace umbra

#include "umbra/surface_heat.hpp"

#include <algorithm>
#include <string>

namespace umbra {
namespace {

struct Material {
  double absorptance;  // share of sunlight absorbed (1 - albedo)
  double heating;      // 1 for dry surfaces; < 1 where evaporation carries heat away
};

Material material(Surface s) noexcept {
  switch (s) {
    case Surface::kAsphalt: return {0.92, 1.0};
    case Surface::kConcrete: return {0.65, 1.0};
    case Surface::kPavers: return {0.70, 1.0};
    case Surface::kUnpaved: return {0.75, 0.8};
    case Surface::kVegetated: return {0.75, 0.25};
    case Surface::kWood: return {0.70, 0.9};
  }
  return {0.65, 1.0};
}

constexpr double kHeatLossWm2K = 25.0;  // convection + linearised long-wave emission
constexpr double kDiffuseShare = 0.15;  // light reaching a shaded surface

}  // namespace

Surface classify_surface(std::string_view surface_tag, std::string_view highway, std::string_view footway) {
  const std::string s(surface_tag);
  if (s == "asphalt") return Surface::kAsphalt;
  if (s == "concrete" || s.rfind("concrete:", 0) == 0 || s == "paved") return Surface::kConcrete;
  if (s == "paving_stones" || s == "sett" || s == "brick" || s == "bricks" || s == "cobblestone" ||
      s == "unhewn_cobblestone" || s == "pebblestone" || s == "metal") {
    return Surface::kPavers;
  }
  if (s == "dirt" || s == "ground" || s == "gravel" || s == "fine_gravel" || s == "compacted" || s == "unpaved" ||
      s == "sand" || s == "earth" || s == "mud" || s == "rock") {
    return Surface::kUnpaved;
  }
  if (s == "grass" || s == "grass_paver") return Surface::kVegetated;
  if (s == "wood") return Surface::kWood;

  // Untagged: the usual material for the way type in the US.
  if (highway == "track") return Surface::kUnpaved;
  if (footway == "crossing") return Surface::kAsphalt;  // painted on the road
  if (highway == "footway" || highway == "pedestrian" || highway == "steps" || highway == "corridor") {
    return Surface::kConcrete;
  }
  return Surface::kAsphalt;  // streets, service roads, cycleways, paths
}

double effective_irradiance(double ghi_now, double ghi_1h_ago, double ghi_2h_ago) noexcept {
  return std::max({ghi_now, 0.6 * ghi_1h_ago, 0.35 * ghi_2h_ago, 0.0});
}

double surface_temperature_c(Surface s, const SurfaceHeatInput& weather, bool shaded) noexcept {
  const Material m = material(s);
  const double light = shaded ? kDiffuseShare * weather.ghi_wm2 : weather.ghi_wm2;
  return weather.air_c + m.heating * m.absorptance * light / kHeatLossWm2K;
}

}  // namespace umbra

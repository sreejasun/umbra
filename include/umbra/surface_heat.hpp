#pragma once

#include <cstdint>
#include <string_view>

#include "umbra/road_graph.hpp"

namespace umbra {

/// What a walkway is made of, as far as heat is concerned.
enum class Surface : std::uint8_t {
  kConcrete = 0,  ///< sidewalks; also the default for paved ways of unknown material
  kAsphalt,       ///< streets, parking lots, crosswalks, most multi-use paths
  kPavers,        ///< paving stones, brick, cobblestone
  kUnpaved,       ///< dirt, gravel, compacted ground
  kVegetated,     ///< grass
  kWood,          ///< boardwalks, bridges
};

/// Edge::flags bits 4-6 hold the surface of a walking edge.
inline constexpr unsigned kEdgeSurfaceShift = 4;
inline constexpr std::uint8_t kEdgeSurfaceMask = 0x70U;

[[nodiscard]] inline Surface edge_surface(const Edge& e) noexcept {
  return static_cast<Surface>((e.flags & kEdgeSurfaceMask) >> kEdgeSurfaceShift);
}

[[nodiscard]] inline std::uint8_t surface_flags(Surface s) noexcept {
  return static_cast<std::uint8_t>(static_cast<unsigned>(s) << kEdgeSurfaceShift);
}

/**
 * Surface of a way from its OSM tags. Uses `surface=*` when present (about
 * half of Tempe's walkways), otherwise the US default for the way type:
 * streets, service roads, crosswalks, cycleways and paths are asphalt;
 * sidewalks, footways, pedestrian areas and steps are concrete.
 */
[[nodiscard]] Surface classify_surface(std::string_view surface_tag, std::string_view highway,
                                       std::string_view footway);

/// Pavement hot enough to burn skin (and dogs' paws) in about a minute: 125 F.
inline constexpr double kHotSurfaceC = 51.7;

/// Weather that heats surfaces at one moment.
struct SurfaceHeatInput {
  double air_c = 0.0;    ///< air temperature
  double ghi_wm2 = 0.0;  ///< effective global horizontal irradiance, see effective_irradiance()
};

/**
 * Sunshine that a surface "remembers": pavement keeps heat for hours, so the
 * irradiance now counts in full and that of one and two hours ago in part
 * (60 % and 35 %). Without it, asphalt would read as cool at sunset.
 */
[[nodiscard]] double effective_irradiance(double ghi_now, double ghi_1h_ago, double ghi_2h_ago) noexcept;

/**
 * Steady-state surface temperature: air temperature plus the absorbed
 * sunshine divided by a combined convective and radiative heat-loss
 * coefficient (25 W/m^2K):
 *
 *     T = T_air + k * a * G / h
 *
 * where a is the material's solar absorptance (asphalt 0.92, aged concrete
 * 0.65, ...), k scales down surfaces cooled by evaporation (grass 0.25), and
 * a shaded surface receives only diffuse light (15 % of G). At a 109 F
 * afternoon with 950 W/m^2 this gives about 172 F for asphalt and 154 F for
 * concrete in the sun, in line with surface temperatures measured in Phoenix.
 */
[[nodiscard]] double surface_temperature_c(Surface s, const SurfaceHeatInput& weather, bool shaded) noexcept;

}  // namespace umbra

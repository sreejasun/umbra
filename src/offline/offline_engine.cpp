#include "offline/offline_engine.hpp"

#include <stdexcept>

#include "server/trip_endpoints.hpp"

namespace umbra::offline {

using server::json;

OfflineEngine::OfflineEngine() = default;
OfflineEngine::~OfflineEngine() = default;

void OfflineEngine::add(std::string_view name, std::string_view text) {
  if (name == "drive") {
    drive_graph_ = parse_overpass_json(text);
  } else if (name == "walk") {
    walk_graph_ = parse_overpass_json(text, {.mode = TravelMode::kWalk});
  } else if (name == "shade") {
    shade_ = parse_shade_casters(text);
  } else if (name == "places") {
    places_ = parse_overpass_places(text);
  } else if (name == "campus") {
    campus_ = parse_campus_buildings(text);
  } else if (name == "water") {
    water_ = parse_water_points(text);
  } else {
    throw std::invalid_argument("Unknown map file '" + std::string(name) + "'");
  }
}

void OfflineEngine::finish(server::RegionInfo region) {
  if (!drive_graph_) throw std::invalid_argument("The road network ('drive') is required");
  // Same assembly as the server (src/server/main.cpp).
  drive_ = std::make_unique<RouteService>(std::move(*drive_graph_),
                                          merge_places(std::move(campus_), std::move(places_)));
  drive_graph_.reset();
  if (walk_graph_ && shade_) {
    walk_network_ = std::make_unique<RouteService>(std::move(*walk_graph_), std::vector<Place>{},
                                                   walking_network_options());
    std::vector<WalkStop> stops;
    for (Place& p : water_) stops.push_back({std::move(p.name), p.position});
    walk_ = std::make_unique<WalkPlanner>(*walk_network_, std::make_shared<const ShadeMap>(std::move(*shade_)),
                                          std::move(stops));
  }
  walk_graph_.reset();
  shade_.reset();
  water_.clear();
  context_ = std::make_unique<server::ApiContext>(
      server::ApiContext{.drive = *drive_, .walk = walk_.get(), .region = std::move(region)});
}

OfflineEngine::Response OfflineEngine::request(std::string_view path, std::string_view params_json) const {
  const auto error = [](int status, const std::string& message) {
    return Response{status, json{{"error", message}}.dump()};
  };
  if (!context_) return error(503, "Offline maps are not loaded");

  const json raw = json::parse(params_json, nullptr, /*allow_exceptions=*/false);
  if (!raw.is_object()) return error(400, "Parameters must be a JSON object");
  server::QueryParams params;
  for (const auto& [key, value] : raw.items()) {
    if (value.is_string()) {
      params.emplace(key, value.get<std::string>());
    } else if (value.is_number() || value.is_boolean()) {
      params.emplace(key, value.dump());
    } else if (!value.is_null()) {
      return error(400, "'" + key + "' must be a string, number or boolean");
    }
  }

  try {
    std::optional<json> body = server::trip_endpoint(*context_, path, params);
    if (!body) return error(404, "Not available offline: " + std::string(path));
    if (body->is_object()) (*body)["engine"] = "device";
    return {200, body->dump()};
  } catch (const server::BadRequest& e) {
    return error(400, e.what());
  } catch (const RoutingError& e) {
    return error(422, e.what());
  }
}

}  // namespace umbra::offline

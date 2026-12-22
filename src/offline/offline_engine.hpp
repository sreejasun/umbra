#pragma once

// The routing engine for the browser: the same core library and trip
// endpoints as the server, built from map files the browser downloaded and
// answering the same JSON. Compiled to WebAssembly by src/offline/wasm_main.cpp
// and natively for the tests.

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "server/trip_queries.hpp"
#include "umbra/osm_loader.hpp"

namespace umbra::offline {

class OfflineEngine {
 public:
  OfflineEngine();
  ~OfflineEngine();
  OfflineEngine(const OfflineEngine&) = delete;
  OfflineEngine& operator=(const OfflineEngine&) = delete;

  /**
   * Parse one map file, named as the server's /map-data/{name}.json: "drive"
   * (required), "places", "campus", "walk", "shade" or "water". Files can be
   * added one at a time so the browser frees each text after parsing.
   * Throws MapLoadError for malformed files and std::invalid_argument for an unknown name.
   */
  void add(std::string_view name, std::string_view text);

  /// Build the route services from the files added so far. Throws if "drive" is missing.
  void finish(server::RegionInfo region);

  struct Response {
    int status = 200;
    std::string body;  ///< JSON; {"error": "..."} when status is not 200
  };

  /**
   * Answer a trip endpoint (see server::kTripEndpoints). `params_json` is a
   * JSON object of query parameters (strings, numbers or booleans). Errors
   * map to the server's status codes: 400 bad parameters, 404 unknown
   * endpoint, 422 no route, 503 maps not loaded. Successful object responses
   * carry "engine": "device".
   */
  [[nodiscard]] Response request(std::string_view path, std::string_view params_json) const;

 private:
  // Parsed files, until finish().
  std::optional<RoadGraph> drive_graph_;
  std::optional<RoadGraph> walk_graph_;
  std::optional<ShadeCasters> shade_;
  std::vector<Place> places_;
  std::vector<Place> campus_;
  std::vector<Place> water_;

  std::unique_ptr<RouteService> drive_;
  std::unique_ptr<RouteService> walk_network_;
  std::unique_ptr<WalkPlanner> walk_;
  std::unique_ptr<server::ApiContext> context_;
};

}  // namespace umbra::offline

#include "server/trip_endpoints.hpp"

#include "umbra/shade_map.hpp"

namespace umbra::server {
namespace {

bool has(const QueryParams& params, const char* key) { return params.find(key) != params.end(); }

TripEnd trip_end(const QueryParams& params, const char* points_key, const char* name_key) {
  if (!has(params, points_key)) throw BadRequest(std::string("Missing parameter '") + points_key + "'");
  return {parse_points(param(params, points_key), points_key), checked_name(param(params, name_key), name_key)};
}

std::int64_t time_or_now(const QueryParams& params) {
  return has(params, "time") ? parse_unix_time(param(params, "time")) : now_unix();
}

bool live_param(const QueryParams& params, const char* key) {
  const std::string v = param(params, key, "live");
  if (v != "live" && v != "off") throw BadRequest(std::string("'") + key + "' must be 'live' or 'off'");
  return v == "live";
}

WalkQuery walk_params(const QueryParams& params) {
  WalkQuery q;
  q.from = trip_end(params, "from", "fromName");
  q.to = trip_end(params, "to", "toName");
  q.options.unix_time = time_or_now(params);
  q.options.preference = parse_shade(param(params, "shade"));
  q.options.algorithm = parse_algorithm(param(params, "algorithm"));
  q.options.record_settled = flag_param(params, "explored", true);
  q.options.avoid_stairs = flag_param(params, "avoidStairs", false);
  q.options.prefer_lit = flag_param(params, "preferLit", true);
  q.options.avoid_hot_surfaces = flag_param(params, "coolSurfaces", false);
  q.live_weather = live_param(params, "weather");
  q.via_water = flag_param(params, "viaWater", false);
  q.alternatives = flag_param(params, "alternatives", false);
  return q;
}

DriveQuery drive_params(const QueryParams& params) {
  DriveQuery q;
  q.from = trip_end(params, "from", "fromName");
  q.to = trip_end(params, "to", "toName");
  q.metric = parse_metric(param(params, "metric"));
  q.algorithm = parse_algorithm(param(params, "algorithm"));
  q.explored = flag_param(params, "explored", true);
  q.live_traffic = live_param(params, "traffic");
  q.live_weather = live_param(params, "weather");
  q.unix_time = time_or_now(params);
  q.avoid_glare = flag_param(params, "avoidGlare", false);
  q.alternatives = flag_param(params, "alternatives", false);
  if (has(params, "glareMaxElevation")) {
    const auto deg = parse_double(param(params, "glareMaxElevation"));
    if (!deg || *deg < 5 || *deg > 60) throw BadRequest("'glareMaxElevation' must be 5-60 degrees");
    q.glare_max_elevation_deg = *deg;
  }
  return q;
}

json info(const ApiContext& ctx) {
  const RouteService& service = ctx.drive;
  const RoadGraph& graph = service.graph();
  const BoundingBox& b = graph.bounds();
  json walking = nullptr;
  if (ctx.walk != nullptr) {
    walking = {{"nodes", ctx.walk->network().graph().node_count()},
               {"edges", ctx.walk->network().graph().edge_count()},
               {"buildings", ctx.walk->shade_map().building_count()},
               {"trees", ctx.walk->shade_map().tree_count()},
               {"waterStops", ctx.walk->stops().size()}};
  }
  return {{"region", {{"name", ctx.region.name},
                      {"timezone", ctx.region.timezone},
                      {"center", to_json(b.center())},
                      {"bounds", json::array({to_json(LatLng{b.min_lat, b.min_lng}),
                                              to_json(LatLng{b.max_lat, b.max_lng})})}}},
          {"graph", {{"nodes", graph.node_count()},
                     {"edges", graph.edge_count()},
                     {"maxSpeedKmh", round_to(graph.max_speed_mps() * 3.6, 1)},
                     {"searchable", service.searchable_count()}}},
          {"walking", walking},
          {"features", {{"weather", ctx.weather != nullptr},
                        {"traffic", ctx.traffic != nullptr},
                        {"accounts", ctx.users != nullptr},
                        {"assistant", ctx.assistant != nullptr}}},
          {"attribution", "Map data © OpenStreetMap contributors (ODbL); weather by Open-Meteo.com "
                          "(CC BY 4.0); traffic © HERE"}};
}

json shadows(const ApiContext& ctx, const QueryParams& params) {
  if (ctx.walk == nullptr) throw RoutingError("Shade data is not loaded on this server");
  const std::string raw = param(params, "bbox");
  double v[4];
  std::size_t start = 0;
  for (int i = 0; i < 4; ++i) {
    const std::size_t comma = i < 3 ? raw.find(',', start) : raw.size();
    if (comma == std::string::npos) throw BadRequest("'bbox' must be 'south,west,north,east'");
    const auto value = parse_double(raw.substr(start, comma - start));
    if (!value) throw BadRequest("'bbox' must be 'south,west,north,east'");
    v[i] = *value;
    start = comma + 1;
  }
  if (v[0] > v[2] || v[1] > v[3]) throw BadRequest("'bbox' must be 'south,west,north,east'");

  constexpr std::size_t kLimit = 2500;
  const SunPosition sun = ctx.walk->sun_at(time_or_now(params));
  const auto shapes = ctx.walk->shade_map().shadows({v[0], v[1], v[2], v[3]}, sun, kLimit);
  json buildings = json::array();
  for (const auto& shape : shapes) {
    buildings.push_back({{"footprint", path_json(shape.footprint)}, {"shadow", path_json(shape.shadow)}});
  }
  return {{"sun", to_json(sun)}, {"buildings", buildings}, {"truncated", shapes.size() >= kLimit}};
}

}  // namespace

std::optional<json> trip_endpoint(const ApiContext& ctx, std::string_view path, const QueryParams& params) {
  if (path == "/api/info") return info(ctx);
  if (path == "/api/nearest") {
    const auto lat = parse_double(param(params, "lat"));
    const auto lng = parse_double(param(params, "lng"));
    if (!lat || !lng) throw BadRequest("Parameters 'lat' and 'lng' are required numbers");
    return to_json(ctx.drive.snap({*lat, *lng}));
  }
  if (path == "/api/search") {
    const auto limit = parse_double(param(params, "limit", "8"));
    if (!limit) throw BadRequest("'limit' must be 1-20");
    return search_query(ctx, param(params, "q"), static_cast<std::size_t>(*limit));
  }
  if (path == "/api/route") return drive_query(ctx, drive_params(params));
  if (path == "/api/walk") return walk_query(ctx, walk_params(params));
  if (path == "/api/walk/departures") {
    const WalkQuery q = walk_params(params);
    const auto step = parse_double(param(params, "step", "900"));
    const auto count = parse_double(param(params, "count", "12"));
    if (!step || !count) throw BadRequest("'step' and 'count' must be numbers");
    return departures_query(ctx, q, q.options.unix_time, static_cast<std::int64_t>(*step),
                            static_cast<int>(*count));
  }
  if (path == "/api/weather") return weather_query(ctx, time_or_now(params));
  if (path == "/api/sun") {
    const std::int64_t time = time_or_now(params);
    json body = to_json(sun_position(ctx.drive.graph().bounds().center(), time));
    body["time"] = time;
    return body;
  }
  if (path == "/api/shadows") return shadows(ctx, params);
  return std::nullopt;
}

}  // namespace umbra::server

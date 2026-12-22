#pragma once

// The read-only trip endpoints (/api/info, /api/route, /api/walk, ...), from
// query parameters to response JSON. The HTTP server and the WebAssembly engine
// both answer through trip_endpoint(), so a route computed on a phone is the
// same as one computed by the server.

#include <array>
#include <optional>
#include <string_view>

#include "server/trip_queries.hpp"

namespace umbra::server {

inline constexpr std::array<std::string_view, 9> kTripEndpoints = {
    "/api/info", "/api/nearest", "/api/search",  "/api/route",   "/api/walk",
    "/api/walk/departures",      "/api/weather", "/api/sun",     "/api/shadows"};

/**
 * Answer one trip endpoint. Throws BadRequest for invalid parameters and
 * RoutingError when there is no answer (no route, a feature that is off);
 * returns nothing for a path that is not in kTripEndpoints.
 */
[[nodiscard]] std::optional<json> trip_endpoint(const ApiContext& ctx, std::string_view path,
                                                const QueryParams& params);

}  // namespace umbra::server

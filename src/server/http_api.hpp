#pragma once

#include <filesystem>
#include <string>
#include <utility>
#include <vector>

#include "server/trip_queries.hpp"

namespace httplib {
class Server;
}

namespace umbra::server {

/// Map files the browser can download to route offline with the WebAssembly engine.
struct OfflineDownload {
  bool engine = false;  ///< the web directory has offline/umbra-engine.wasm (scripts/build_wasm.sh)
  std::vector<std::pair<std::string, std::filesystem::path>> files;  ///< name ("drive", "walk", ...) -> file
};

/// Register all /api/* endpoints, and /map-data/* for `offline`, on `server`.
/// `context`, `offline` (and everything they point to) must outlive the server.
/// Account and assistant endpoints are registered only when those features are enabled.
void register_api(httplib::Server& server, const ApiContext& context, const OfflineDownload& offline);

}  // namespace umbra::server

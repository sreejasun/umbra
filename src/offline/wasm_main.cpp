// WebAssembly entry points for web/js/engine-worker.js. Strings cross the
// boundary as UTF-8 in the module's memory: the caller allocates arguments
// with stringToNewUTF8() and frees them; results stay valid until the next call.

#include <emscripten/emscripten.h>

#include <exception>
#include <string>

#include <nlohmann/json.hpp>

#include "offline/offline_engine.hpp"

namespace {

umbra::offline::OfflineEngine& engine() {
  static umbra::offline::OfflineEngine instance;
  return instance;
}

std::string& result() {
  static std::string text;
  return text;
}

const char* reply(int status, const std::string& body) {
  result() = R"({"status":)" + std::to_string(status) + R"(,"body":)" + body + "}";
  return result().c_str();
}

const char* failure(const std::exception& e) {
  return reply(500, nlohmann::json{{"error", e.what()}}.dump());
}

}  // namespace

extern "C" {

/// Parse one map file (see OfflineEngine::add). Returns {"status", "body"}.
EMSCRIPTEN_KEEPALIVE const char* umbra_add(const char* name, const char* text) {
  try {
    engine().add(name, text);
    return reply(200, "{}");
  } catch (const std::exception& e) {
    return failure(e);
  }
}

/// Build the route services once every file is added.
EMSCRIPTEN_KEEPALIVE const char* umbra_finish(const char* region, const char* time_zone) {
  try {
    engine().finish({region, time_zone});
    return reply(200, "{}");
  } catch (const std::exception& e) {
    return failure(e);
  }
}

/// Answer GET `path` with query parameters given as a JSON object.
EMSCRIPTEN_KEEPALIVE const char* umbra_request(const char* path, const char* params_json) {
  try {
    const auto response = engine().request(path, params_json);
    return reply(response.status, response.body);
  } catch (const std::exception& e) {
    return failure(e);
  }
}

}  // extern "C"

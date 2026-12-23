#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "server/api_common.hpp"
#include "umbra/http_types.hpp"

namespace umbra::server {

struct ApiContext;
struct RegionInfo;

/// The language-model provider failed or returned something unusable.
class AssistantError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

/// One earlier message of the chat ("user" or "assistant").
struct ChatTurn {
  std::string role;
  std::string content;
};

/**
 * One question and what the app knows around it. Built per request by the
 * HTTP layer. `places` maps names the model may use ("me", "start", "Home")
 * to points: the server resolves them, so the user's exact location and
 * saved addresses are never sent to the model provider.
 */
struct AssistantRequest {
  std::string question;
  std::vector<ChatTurn> history;  ///< earlier turns of this chat, oldest first
  std::string situation;          ///< for the model: time, trip on screen, route settings, place names
  std::vector<std::pair<std::string, LatLng>> places;
  std::int64_t now = 0;                 ///< Unix seconds
  int utc_offset_min = 0;               ///< the map's local time = UTC + offset, for "18:00"
  std::optional<std::int64_t> user_id;  ///< signed-in user (save_place)
};

/// What a tool hands back: a compact view for the model, optionally the full
/// route JSON for the map, and optionally an action for the app.
struct ToolResult {
  json for_model;
  json for_map = nullptr;
  json action = nullptr;  ///< e.g. {"type": "open", "screen": "settings"}; applied by the web app
};

/// A function the model may call. `parameters` is a JSON Schema object.
struct AssistantTool {
  std::string name;
  std::string description;
  json parameters;
  std::function<ToolResult(const json& arguments, const AssistantRequest& request)> run;
};

struct AssistantAnswer {
  std::string text;
  json route = nullptr;          ///< the last route a tool planned, for the map
  json actions = json::array();  ///< app actions, in the order the tools ran
  std::vector<std::string> tools_used;
};

/// Progress while an answer is produced (all optional).
struct AssistantEvents {
  std::function<void(std::string_view text)> on_text;    ///< answer text as it streams in
  std::function<void(const std::string& tool)> on_tool;  ///< a tool is about to run
};

struct AssistantOptions {
  std::string url = "https://api.groq.com/openai/v1/chat/completions";
  std::string model = "openai/gpt-oss-120b";
  std::string reasoning_effort = "low";  ///< "low" | "medium" | "high"; empty for models that don't reason
  int max_rounds = 6;                    ///< model calls per question (bounds cost and latency)
  int max_output_tokens = 1500;          ///< per call, including reasoning
};

/**
 * Natural-language trip planning with tool calling over an OpenAI-compatible
 * Chat Completions API (Groq by default), streamed.
 *
 * The loop: send the chat with the tool list; while the model answers with
 * `tool_calls`, run each tool on Umbra's own engine and append the results
 * (role "tool"); stop at a text answer or after `max_rounds`. The API is
 * stateless, so every call resends the conversation. The model never sees the
 * API key, the account, or exact positions, only the question, the situation
 * text, earlier turns and tool results. The HTTP client is injected, so tests
 * run against a fake model.
 */
class TripAssistant {
 public:
  TripAssistant(HttpPostStream post, std::string api_key, std::vector<AssistantTool> tools,
                AssistantOptions options = {});

  /// Throws AssistantError if the provider fails.
  [[nodiscard]] AssistantAnswer ask(const AssistantRequest& request, const AssistantEvents& events = {}) const;

 private:
  struct Reply {
    std::string text;
    json tool_calls = json::array();
  };
  [[nodiscard]] Reply call_model(const json& body, const AssistantEvents& events) const;

  HttpPostStream post_;
  std::string api_key_;
  std::vector<AssistantTool> tools_;
  json tool_specs_;
  AssistantOptions options_;
};

/// The trip on the user's screen.
struct ScreenTrip {
  std::string mode;  ///< "walk" | "drive"
  std::string from_name;
  std::string to_name;
  LatLng from;
  LatLng to;
  std::int64_t depart = 0;
};

/// Route settings the app sends (all optional): shade, step_free, dog_safe, via_water, avoid_glare, low_visor.
struct RouteSettings {
  std::string shade;
  std::vector<std::string> on;  ///< the boolean settings that are on, e.g. {"dog_safe"}
};

/**
 * Fill `request.situation` (the text the model reads) and `request.places`
 * (names it may use). Positions go into `places` only, never into the text:
 * "me" is the user's position, "start" / "destination" the trip on screen,
 * and saved places keep their names.
 */
void describe_situation(AssistantRequest& request, const RegionInfo& region, const std::optional<LatLng>& position,
                        const std::optional<ScreenTrip>& trip, const RouteSettings& settings,
                        const std::vector<std::pair<std::string, LatLng>>& saved_places);

/**
 * A tool result in US units, so the model quotes numbers instead of converting
 * them (which it gets wrong): fields named by their metric unit become plain
 * names with text values, e.g. distanceM 2349.9 -> distance "1.5 mi",
 * durationS -> "28 min", airC -> "57 °F", windKmh -> "mph", precipitationMm -> "in".
 */
[[nodiscard]] nlohmann::json in_us_units(const nlohmann::json& value);

/// "Mon 2026-12-22 16:40" in the map's local time.
[[nodiscard]] std::string format_local_time(std::int64_t unix_time, int utc_offset_min);

/**
 * A departure as the model writes it: a Unix time (number), "now", local
 * "HH:MM" (24 h, or with "am"/"pm"), or "tomorrow HH:MM". A time of day more
 * than 30 minutes past means tomorrow. Throws BadRequest otherwise.
 */
[[nodiscard]] std::int64_t parse_departure(const json& value, std::int64_t now, int utc_offset_min);

/// Umbra's tools: search_places, plan_walk, plan_drive, get_weather, best_departure,
/// find_water, save_place, set_route_options, open_screen, start_navigation.
/// `ctx` must outlive the tools.
[[nodiscard]] std::vector<AssistantTool> trip_tools(const ApiContext& ctx);

}  // namespace umbra::server

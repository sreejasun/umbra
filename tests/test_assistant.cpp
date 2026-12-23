// The trip assistant: its streamed tool-calling loop against a scripted fake
// model, departure parsing, the situation it describes, and Umbra's tools.

#include <gtest/gtest.h>

#include <deque>
#include <memory>

#include "server/assistant.hpp"
#include "server/trip_queries.hpp"
#include "umbra/osm_loader.hpp"

namespace umbra::server {
namespace {

/// Server-sent events for one streamed reply: text, or tool calls.
std::string stream_text(const std::string& text) {
  std::string out;
  for (std::size_t i = 0; i < text.size(); i += 4) {  // several deltas
    out += "data: " + json{{"choices", {{{"delta", {{"content", text.substr(i, 4)}}}}}}}.dump() + "\n\n";
  }
  return out + "data: [DONE]\n\n";
}

std::string stream_tool_call(const std::string& name, const json& args, const std::string& id) {
  const std::string raw = args.dump();
  const std::size_t half = raw.size() / 2;  // arguments arrive in two pieces
  const json first = {{"index", 0},
                      {"id", id},
                      {"type", "function"},
                      {"function", {{"name", name}, {"arguments", raw.substr(0, half)}}}};
  const json second = {{"index", 0}, {"function", {{"arguments", raw.substr(half)}}}};
  return "data: " + json{{"choices", {{{"delta", {{"tool_calls", {first}}}}}}}}.dump() + "\r\n\r\n" +
         "data: " + json{{"choices", {{{"delta", {{"tool_calls", {second}}}}}}}}.dump() + "\n\n" + "data: [DONE]\n\n";
}

/// Replays canned streams in small pieces and records every request.
struct FakeModel {
  std::deque<std::string> replies;
  std::vector<json> requests;
  std::vector<std::string> headers;
  int status = 200;
  int retry_after = 0;

  HttpPostStream client() {
    return [this](const std::string&, const std::string& body, const std::vector<std::string>& h,
                  const std::function<bool(std::string_view)>& on_data) {
      requests.push_back(json::parse(body));
      headers = h;
      if (status != 200) throw HttpStatusError(status, retry_after);
      if (replies.empty()) throw std::runtime_error("no more replies");
      const std::string reply = replies.front();
      replies.pop_front();
      for (std::size_t i = 0; i < reply.size(); i += 7) {  // chunks split lines and events
        if (!on_data(std::string_view(reply).substr(i, 7))) return;
      }
    };
  }
};

std::vector<AssistantTool> echo_tool(int& calls) {
  return {{"double_it",
           "Doubles x.",
           {{"type", "object"}, {"properties", {{"x", {{"type", "number"}}}}}},
           [&calls](const json& args, const AssistantRequest&) {
             ++calls;
             return ToolResult{{{"result", args.value("x", 0.0) * 2}}, {{"geometry", "route"}}, {{"type", "navigate"}}};
           }}};
}

AssistantRequest question(const std::string& text) {
  AssistantRequest r;
  r.question = text;
  r.situation = "Situation: test.";
  return r;
}

TEST(TripAssistant, RunsToolsThenStreamsTheAnswer) {
  FakeModel model;
  model.replies.push_back(stream_tool_call("double_it", {{"x", 21}}, "c1"));
  model.replies.push_back(stream_text("It is 42."));
  int calls = 0;
  TripAssistant assistant(model.client(), "KEY", echo_tool(calls), {});

  std::string streamed;
  std::vector<std::string> tools;
  AssistantRequest r = question("What is 21 doubled?");
  r.history = {{"user", "hi"}, {"assistant", "Hello!"}};
  const AssistantAnswer answer =
      assistant.ask(r, {.on_text = [&](std::string_view t) { streamed += t; },
                        .on_tool = [&](const std::string& name) { tools.push_back(name); }});
  EXPECT_EQ(answer.text, "It is 42.");
  EXPECT_EQ(streamed, "It is 42.");
  EXPECT_EQ(tools, std::vector<std::string>{"double_it"});
  EXPECT_EQ(calls, 1);
  EXPECT_EQ(answer.tools_used, std::vector<std::string>{"double_it"});
  EXPECT_EQ(answer.route["geometry"], "route") << "the map gets the tool's route";
  ASSERT_EQ(answer.actions.size(), 1U);
  EXPECT_EQ(answer.actions[0]["type"], "navigate");

  ASSERT_EQ(model.requests.size(), 2U);
  const json& first = model.requests[0];
  EXPECT_TRUE(first["stream"]);
  EXPECT_EQ(first["model"], "openai/gpt-oss-120b");
  EXPECT_EQ(first["reasoning_effort"], "low");
  EXPECT_EQ(first["tools"][0]["function"]["name"], "double_it");
  const json& messages = first["messages"];
  ASSERT_EQ(messages.size(), 4U) << "system, two history turns, question";
  EXPECT_NE(messages[0]["content"].get<std::string>().find("Situation: test."), std::string::npos);
  EXPECT_EQ(messages[1]["content"], "hi");
  EXPECT_EQ(messages[2]["role"], "assistant");
  EXPECT_EQ(messages[3]["content"], "What is 21 doubled?");

  // The stateless API gets the whole conversation again, with the tool round.
  const json& again = model.requests[1]["messages"];
  ASSERT_EQ(again.size(), 6U);
  EXPECT_EQ(again[4]["tool_calls"][0]["id"], "c1");
  EXPECT_EQ(again[4]["tool_calls"][0]["function"]["arguments"], json({{"x", 21}}).dump()) << "pieces joined";
  EXPECT_EQ(again[5]["role"], "tool");
  EXPECT_EQ(again[5]["tool_call_id"], "c1");
  EXPECT_EQ(json::parse(again[5]["content"].get<std::string>())["result"], 42.0);
  EXPECT_EQ(model.headers.front(), "Authorization: Bearer KEY");
}

TEST(TripAssistant, ReportsToolErrorsToTheModel) {
  FakeModel model;
  model.replies.push_back(stream_tool_call("teleport", json::object(), "c1"));
  model.replies.push_back(stream_text("I can't do that."));
  int calls = 0;
  TripAssistant assistant(model.client(), "KEY", echo_tool(calls), {});
  EXPECT_EQ(assistant.ask(question("Teleport me")).text, "I can't do that.");
  const std::string sent = model.requests[1]["messages"].back()["content"];
  EXPECT_NE(sent.find("Unknown tool"), std::string::npos);
}

TEST(TripAssistant, StopsAfterMaxRounds) {
  FakeModel model;
  for (int i = 0; i < 10; ++i) model.replies.push_back(stream_tool_call("double_it", {{"x", 1}}, "c"));
  int calls = 0;
  AssistantOptions options;
  options.max_rounds = 3;
  options.reasoning_effort = "";
  TripAssistant assistant(model.client(), "KEY", echo_tool(calls), options);
  const AssistantAnswer answer = assistant.ask(question("loop forever"));
  EXPECT_EQ(model.requests.size(), 3U);
  EXPECT_FALSE(model.requests[0].contains("reasoning_effort")) << "off for models that don't reason";
  EXPECT_EQ(model.requests[1]["tool_choice"], "auto");
  EXPECT_EQ(model.requests[2]["tool_choice"], "none") << "the last round must answer";
  EXPECT_NE(answer.text.find("couldn't finish"), std::string::npos);
}

TEST(TripAssistant, ProviderFailuresBecomeAssistantErrors) {
  int calls = 0;
  FakeModel offline;  // no replies: the fake throws like a network error
  EXPECT_THROW((void)TripAssistant(offline.client(), "KEY", echo_tool(calls), {}).ask(question("hi")), AssistantError);

  FakeModel garbage;
  garbage.replies.push_back("not server-sent events");
  EXPECT_THROW((void)TripAssistant(garbage.client(), "KEY", echo_tool(calls), {}).ask(question("hi")), AssistantError);

  FakeModel failing;  // an error in the middle of the stream
  failing.replies.push_back("data: " + json{{"error", {{"message", "model overloaded"}}}}.dump() + "\n\n");
  try {
    (void)TripAssistant(failing.client(), "KEY", echo_tool(calls), {}).ask(question("hi"));
    FAIL() << "expected AssistantError";
  } catch (const AssistantError& e) {
    EXPECT_NE(std::string(e.what()).find("model overloaded"), std::string::npos);
  }

  FakeModel limited;
  limited.status = 429;
  limited.retry_after = 42;
  try {
    (void)TripAssistant(limited.client(), "KEY", echo_tool(calls), {}).ask(question("hi"));
    FAIL() << "expected AssistantError";
  } catch (const AssistantError& e) {
    EXPECT_NE(std::string(e.what()).find("42 seconds"), std::string::npos);
  }
}

TEST(TripAssistant, RequiresAKey) {
  int calls = 0;
  FakeModel model;
  EXPECT_THROW(TripAssistant(model.client(), "", echo_tool(calls), {}), std::invalid_argument);
}

// ----------------------------------------------------------- departures

constexpr std::int64_t kNoon = 1797881400 - 30 * 60;  // 2026-12-21 12:00 MST (UTC-7)
constexpr int kMst = -7 * 60;

TEST(ParseDeparture, ReadsLocalTimes) {
  EXPECT_EQ(parse_departure(nullptr, kNoon, kMst), kNoon);
  EXPECT_EQ(parse_departure("now", kNoon, kMst), kNoon);
  EXPECT_EQ(parse_departure(1797900000, kNoon, kMst), 1797900000);
  EXPECT_EQ(parse_departure("18:00", kNoon, kMst), kNoon + 6 * 3600);
  EXPECT_EQ(parse_departure("6pm", kNoon, kMst), kNoon + 6 * 3600);
  EXPECT_EQ(parse_departure("6:30 PM", kNoon, kMst), kNoon + 6 * 3600 + 1800);
  EXPECT_EQ(parse_departure("12am", kNoon, kMst), kNoon + 12 * 3600) << "midnight tonight";
  EXPECT_EQ(parse_departure("11:45", kNoon, kMst), kNoon - 15 * 60) << "a few minutes ago: today";
  EXPECT_EQ(parse_departure("07:30", kNoon, kMst), kNoon + 19 * 3600 + 1800) << "long past: tomorrow";
  EXPECT_EQ(parse_departure("tomorrow 12:00", kNoon, kMst), kNoon + 86400);
}

TEST(ParseDeparture, RejectsNonsense) {
  for (const char* bad : {"soon", "25:00", "12:60", "13pm", "18:00:00", "7"}) {
    EXPECT_THROW((void)parse_departure(bad, kNoon, kMst), BadRequest) << bad;
  }
  EXPECT_THROW((void)parse_departure(json::array(), kNoon, kMst), BadRequest);
}

TEST(InUsUnits, ConvertsMetricFieldsSoTheModelNeverDoes) {
  const json metric = {
      {"summary", {{"distanceM", 2349.9}, {"durationS", 1691.9}, {"shadePct", 86.5}, {"maxSurfaceC", 21.5}}},
      {"weather", {{"windKmh", 22.3}, {"precipitationMm", 2.54}, {"description", "Clear sky"}, {"time", 1797981298}}},
      {"conditions", {{"glare", false}, {"glareS", 4000.0}}},
      {"stops", json::array({{{"straightLineM", 50.0}}})},
  };
  const json us = in_us_units(metric);
  EXPECT_EQ(us["summary"]["distance"], "1.5 mi");  // not 2.4 mi, as the model once said
  EXPECT_EQ(us["summary"]["duration"], "28 min");
  EXPECT_EQ(us["summary"]["shadePct"], 86.5);  // percentages and other fields stay as they are
  EXPECT_EQ(us["summary"]["maxSurface"], "71 °F");
  EXPECT_EQ(us["weather"]["wind"], "14 mph");
  EXPECT_EQ(us["weather"]["precipitation"], "0.10 in");
  EXPECT_EQ(us["weather"]["description"], "Clear sky");
  EXPECT_EQ(us["weather"]["time"], 1797981298);
  EXPECT_EQ(us["conditions"]["glare"], false);  // the plain name is taken
  EXPECT_EQ(us["conditions"]["glareTime"], "1 h 7 min");
  EXPECT_EQ(us["stops"][0]["straightLine"], "164 ft");
  EXPECT_FALSE(us["summary"].contains("distanceM"));
}

TEST(Situation, NamesPlacesWithoutSendingCoordinates) {
  AssistantRequest r;
  r.now = kNoon;
  r.utc_offset_min = kMst;
  const ScreenTrip trip{"walk", "Hayden Library", "", {33.4192, -111.9345}, {33.4215, -111.9361}, kNoon + 3600};
  describe_situation(r, {"Tempe, Arizona", "America/Phoenix"}, LatLng{33.4171, -111.9338}, trip,
                     {"max", {"dog_safe"}}, {{"Home", {33.4011, -111.9277}}});

  ASSERT_EQ(r.places.size(), 4U);
  EXPECT_EQ(r.places[0].first, "me");
  EXPECT_EQ(r.places[1].first, "start");
  EXPECT_EQ(r.places[3].first, "Home");
  const std::string& text = r.situation;
  EXPECT_NE(text.find("Mon 2026-12-21 12:00"), std::string::npos) << text;
  EXPECT_NE(text.find("UTC-07:00"), std::string::npos);
  EXPECT_NE(text.find("'Home'"), std::string::npos);
  EXPECT_NE(text.find("walk from Hayden Library (start) to a map point (destination), leaving Mon 2026-12-21 13:00"),
            std::string::npos)
      << text;
  EXPECT_NE(text.find("shade max; on: dog_safe"), std::string::npos);
  for (const char* secret : {"33.4", "111.9"}) EXPECT_EQ(text.find(secret), std::string::npos) << "no coordinates";

  AssistantRequest unknown;
  describe_situation(unknown, {"Tempe", "UTC"}, std::nullopt, std::nullopt, {}, {});
  EXPECT_TRUE(unknown.places.empty());
  EXPECT_NE(unknown.situation.find("location is unknown"), std::string::npos);
}

// ----------------------------------------------------------------- tools

class TripToolsTest : public ::testing::Test {
 protected:
  void SetUp() override {
    const std::string dir = UMBRA_TEST_DATA_DIR;
    drive_ = std::make_unique<RouteService>(load_overpass_file(dir + "/mini_city.osm.json"));
    walk_network_ = std::make_unique<RouteService>(load_overpass_file(dir + "/mini_walk.osm.json", {TravelMode::kWalk}),
                                                   std::vector<Place>{}, walking_network_options());
    std::vector<WalkStop> stops;
    for (Place& p : load_water_file(dir + "/mini_water.json")) stops.push_back({p.name, p.position});
    walk_ = std::make_unique<WalkPlanner>(*walk_network_, std::make_shared<const ShadeMap>(ShadeCasters{}),
                                          std::move(stops));
    ctx_ = std::make_unique<ApiContext>(
        ApiContext{.drive = *drive_, .walk = walk_.get(), .region = {"Mini", "UTC"}});
    tools_ = trip_tools(*ctx_);
    request_.now = kNoon;
    request_.utc_offset_min = kMst;
    request_.places = {{"me", {33.4000, -111.9400}}, {"Home", {33.4010, -111.9380}}};
  }

  ToolResult run(const std::string& name, const json& args) {
    for (const AssistantTool& t : tools_) {
      if (t.name == name) return t.run(args, request_);
    }
    throw std::logic_error("no tool " + name);
  }

  std::unique_ptr<RouteService> drive_;
  std::unique_ptr<RouteService> walk_network_;
  std::unique_ptr<WalkPlanner> walk_;
  std::unique_ptr<ApiContext> ctx_;
  std::vector<AssistantTool> tools_;
  AssistantRequest request_;
};

TEST_F(TripToolsTest, ResolvesPlaceNamesOnTheServer) {
  const ToolResult walk = run("plan_walk", {{"from", "me"}, {"to", "home"}, {"depart", "18:00"}});
  EXPECT_TRUE(walk.for_model["found"]);
  EXPECT_EQ(walk.for_model["to"], "Home");
  EXPECT_EQ(walk.for_model["depart"], "Mon 2026-12-21 18:00");
  EXPECT_FALSE(walk.for_model["summary"].contains("computeMs")) << "no engine statistics for the model";
  EXPECT_TRUE(walk.for_model["summary"].contains("litPct")) << "after dark, street lighting matters";
  const ToolResult noon = run("plan_walk", {{"from", "me"}, {"to", "home"}, {"depart", "12:00"}});
  EXPECT_FALSE(noon.for_model["summary"].contains("litPct")) << "in daylight it was mistaken for sunshine";
  EXPECT_TRUE(walk.for_map["found"]) << "the full route goes to the map";

  const ToolResult drive = run("plan_drive", {{"from", "me"}, {"to", "33.4010,-111.9380"}});
  EXPECT_TRUE(drive.for_model["found"]);
}

TEST_F(TripToolsTest, FindsTheNearestWater) {
  const json result = run("find_water", {{"near", "me"}, {"count", 9}}).for_model;
  ASSERT_FALSE(result["fountains"].empty());
  EXPECT_LE(result["fountains"].size(), 5U);
  const json& nearest = result["fountains"][0];
  EXPECT_TRUE(nearest.contains("place")) << "usable as a plan_walk destination";
  for (std::size_t i = 1; i < result["fountains"].size(); ++i) {
    EXPECT_GE(result["fountains"][i]["straightLineM"], result["fountains"][i - 1]["straightLineM"]);
  }
}

TEST_F(TripToolsTest, SearchesNearestFirst) {
  const json any = run("search_places", {{"query", "avenue"}}).for_model["results"];
  const json near = run("search_places", {{"query", "avenue"}, {"near", "me"}}).for_model["results"];
  ASSERT_GE(near.size(), 2U);
  EXPECT_FALSE(any[0].contains("straightLineM"));
  for (std::size_t i = 1; i < near.size(); ++i) EXPECT_GE(near[i]["straightLineM"], near[i - 1]["straightLineM"]);
  EXPECT_TRUE(near[0].contains("place")) << "a 'lat,lng' the route tools accept";
  EXPECT_FALSE(near[0].contains("position"));
  EXPECT_TRUE(run("plan_walk", {{"from", "me"}, {"to", near[0]["place"]}}).for_model["found"]);
}

TEST_F(TripToolsTest, ExplainsTheApp) {
  const std::string guide = run("app_help", json::object()).for_model["guide"];
  for (const char* topic : {"NAVIGATION", "ROUTE OPTIONS", "PROFILE & SETTINGS", "SAFETY", "OFFLINE", "Dijkstra"}) {
    EXPECT_NE(guide.find(topic), std::string::npos) << topic;
  }
}

TEST_F(TripToolsTest, ReturnsAppActions) {
  const ToolResult opened = run("open_screen", {{"screen", "offline"}});
  EXPECT_EQ(opened.action, json({{"type", "open"}, {"screen", "offline"}}));
  EXPECT_THROW((void)run("open_screen", {{"screen", "admin"}}), BadRequest);

  const ToolResult options = run("set_route_options", {{"dog_safe", true}, {"shade", "max"}, {"mode", "walk"}});
  EXPECT_EQ(options.action, json({{"type", "options"}, {"dog_safe", true}, {"shade", "max"}, {"mode", "walk"}}));
  EXPECT_THROW((void)run("set_route_options", {{"mode", "fly"}}), BadRequest);

  EXPECT_EQ(run("start_navigation", json::object()).action["type"], "navigate");
  EXPECT_THROW((void)run("save_place", {{"name", "Gym"}, {"place", "me"}}), RoutingError) << "needs an account";
}

}  // namespace
}  // namespace umbra::server

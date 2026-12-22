// JSON HTTP API. See docs/API.md for every endpoint, parameter and response.
//
// Trips:    GET  /api/health, /api/info, /api/nearest, /api/search, /api/route, /api/walk,
//                /api/walk/departures, /api/weather, /api/sun, /api/shadows
// Accounts: POST /api/auth/register, /api/auth/login, /api/auth/logout
//           GET/DELETE /api/me, GET /api/me/export, GET/POST /api/me/places,
//           DELETE /api/me/places/{id}, GET/POST/DELETE /api/me/trips
// Assistant: POST /api/assistant
// Offline:  GET  /map-data/{name}.json (map files for the WebAssembly engine)

#include "server/http_api.hpp"

#include <functional>
#include <memory>
#include <system_error>

#include <httplib.h>

#include "server/assistant.hpp"
#include "server/security.hpp"
#include "server/trip_endpoints.hpp"
#include "umbra/user_store.hpp"

namespace umbra::server {
namespace {

constexpr const char* kSessionCookie = "umbra_session";

using Handler = std::function<void(const httplib::Request&, httplib::Response&)>;

void send_json(httplib::Response& res, const json& body, int status = 200) {
  res.status = status;
  res.set_header("Cache-Control", "no-store");
  res.set_content(body.dump(), "application/json");
}

void send_error(httplib::Response& res, int status, const std::string& message) {
  send_json(res, {{"error", message}}, status);
}

Handler guarded(Handler handler) {
  return [handler = std::move(handler)](const httplib::Request& req, httplib::Response& res) {
    try {
      handler(req, res);
    } catch (const BadRequest& e) {
      send_error(res, 400, e.what());
    } catch (const Unauthorized& e) {
      send_error(res, 401, e.what());
    } catch (const TooManyRequests& e) {
      res.set_header("Retry-After", "60");
      send_error(res, 429, e.what());
    } catch (const RoutingError& e) {
      send_error(res, 422, e.what());
    } catch (const AccountError& e) {
      send_error(res, 422, e.what());
    }
  };
}

// ------------------------------------------------------------- offline

json offline_json(const OfflineDownload& offline) {
  json files = json::array();
  std::uintmax_t total = 0;
  for (const auto& [name, path] : offline.files) {
    std::error_code ec;
    const std::uintmax_t bytes = std::filesystem::file_size(path, ec);
    if (ec) continue;
    files.push_back({{"name", name}, {"url", "/map-data/" + name + ".json"}, {"bytes", bytes}});
    total += bytes;
  }
  return {{"engine", offline.engine}, {"files", files}, {"bytes", total}};
}

/// Only the configured files are served, by name: no path from the request reaches the file system.
void register_offline_routes(httplib::Server& server, const OfflineDownload& offline) {
  for (const auto& [name, path] : offline.files) {
    server.Get("/map-data/" + name + ".json", [file = path.string()](const httplib::Request&, httplib::Response& res) {
      res.set_header("Cache-Control", "no-cache");
      res.set_file_content(file, "application/json");
    });
  }
}

// ------------------------------------------------------------ accounts

std::string session_token(const httplib::Request& req) {
  const std::string cookies = req.get_header_value("Cookie");
  const std::string prefix = std::string(kSessionCookie) + "=";
  for (std::size_t start = 0; start < cookies.size();) {
    std::size_t end = cookies.find(';', start);
    if (end == std::string::npos) end = cookies.size();
    std::string item = cookies.substr(start, end - start);
    item.erase(0, item.find_first_not_of(' '));
    if (item.rfind(prefix, 0) == 0) return item.substr(prefix.size());
    start = end + 1;
  }
  return {};
}

std::string session_cookie(const std::string& token, std::int64_t max_age, bool https) {
  std::string cookie = std::string(kSessionCookie) + "=" + token + "; Path=/; HttpOnly; SameSite=Strict; Max-Age=" +
                       std::to_string(max_age);
  if (https) cookie += "; Secure";
  return cookie;
}

/// State-changing requests must carry a custom header. Browsers refuse to send
/// one cross-site without a CORS preflight (which this server never grants),
/// so together with SameSite=Strict cookies this stops cross-site request forgery.
void require_same_origin(const httplib::Request& req) {
  if (req.get_header_value("X-Umbra-Request") != "1") throw BadRequest("Missing X-Umbra-Request header");
}

json body_json(const httplib::Request& req) {
  json body = json::parse(req.body, nullptr, /*allow_exceptions=*/false);
  if (!body.is_object()) throw BadRequest("Request body must be a JSON object");
  return body;
}

std::string body_string(const json& body, const char* key) {
  const auto it = body.find(key);
  return it != body.end() && it->is_string() ? it->get<std::string>() : std::string{};
}

LatLng body_point(const json& body, const char* key) {
  const auto it = body.find(key);
  if (it == body.end() || !it->is_array() || it->size() != 2 || !(*it)[0].is_number() || !(*it)[1].is_number()) {
    throw BadRequest(std::string("'") + key + "' must be [lat, lng]");
  }
  return {(*it)[0].get<double>(), (*it)[1].get<double>()};
}

json user_json(const User& u) {
  return {{"id", u.id}, {"email", u.email}, {"name", u.display_name}, {"createdAt", u.created_at}};
}

json place_json(const SavedPlace& p) {
  return {{"id", p.id}, {"name", p.name}, {"position", to_json(p.position)}, {"createdAt", p.created_at}};
}

json trip_json(const TripRecord& t) {
  return {{"id", t.id},           {"mode", t.mode},           {"fromName", t.from_name}, {"from", to_json(t.from)},
          {"toName", t.to_name}, {"to", to_json(t.to)}, {"createdAt", t.created_at}};
}

void register_account_routes(httplib::Server& server, const ApiContext& ctx) {
  UserStore& store = *ctx.users;
  // Password guessing: 5 attempts, then one every 12 s, per IP (Argon2id is also deliberately slow).
  auto auth_limiter = std::make_shared<RateLimiter>(1.0 / 12.0, 5.0);
  const bool https = ctx.https;
  const bool trust_proxy = ctx.trust_proxy;

  auto signed_in = [&store](const httplib::Request& req) {
    const auto user = store.user_for_token(session_token(req));
    if (!user) throw Unauthorized("Please sign in");
    return *user;
  };
  auto limit_auth = [auth_limiter, trust_proxy](const httplib::Request& req) {
    if (!auth_limiter->allow(client_ip(req, trust_proxy))) {
      throw TooManyRequests("Too many attempts. Wait a minute and try again.");
    }
  };
  auto start_session = [https](httplib::Response& res, const Session& s) {
    res.set_header("Set-Cookie", session_cookie(s.token, UserStore::kSessionSeconds, https));
    send_json(res, {{"user", user_json(s.user)}});
  };

  server.Post("/api/auth/register", guarded([&store, limit_auth, start_session](const httplib::Request& req,
                                                                               httplib::Response& res) {
    require_same_origin(req);
    limit_auth(req);
    const json body = body_json(req);
    const std::string email = body_string(body, "email");
    const std::string password = body_string(body, "password");
    (void)store.create_user(email, password, body_string(body, "name"));
    start_session(res, store.login(email, password));
  }));

  server.Post("/api/auth/login", guarded([&store, limit_auth, start_session](const httplib::Request& req,
                                                                            httplib::Response& res) {
    require_same_origin(req);
    limit_auth(req);
    const json body = body_json(req);
    start_session(res, store.login(body_string(body, "email"), body_string(body, "password")));
  }));

  server.Post("/api/auth/logout", guarded([&store, https](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    store.logout(session_token(req));
    res.set_header("Set-Cookie", session_cookie("", 0, https));
    send_json(res, {{"ok", true}});
  }));

  // Signed out is a normal state for the UI, not an error.
  server.Get("/api/me", guarded([&store](const httplib::Request& req, httplib::Response& res) {
    const auto user = store.user_for_token(session_token(req));
    send_json(res, {{"user", user ? user_json(*user) : json(nullptr)}});
  }));

  server.Delete("/api/me", guarded([&store, signed_in, https](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    store.delete_user(signed_in(req).id);
    res.set_header("Set-Cookie", session_cookie("", 0, https));
    send_json(res, {{"deleted", true}});
  }));

  server.Get("/api/me/export", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    const User user = signed_in(req);
    json places = json::array();
    for (const SavedPlace& p : store.places(user.id)) places.push_back(place_json(p));
    json trips = json::array();
    for (const TripRecord& t : store.trips(user.id)) trips.push_back(trip_json(t));
    res.set_header("Content-Disposition", "attachment; filename=\"umbra-export.json\"");
    send_json(res, {{"user", user_json(user)}, {"places", places}, {"trips", trips}});
  }));

  server.Get("/api/me/places", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    json places = json::array();
    for (const SavedPlace& p : store.places(signed_in(req).id)) places.push_back(place_json(p));
    send_json(res, {{"places", places}});
  }));

  server.Post("/api/me/places", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    const User user = signed_in(req);
    const json body = body_json(req);
    send_json(res, place_json(store.add_place(user.id, body_string(body, "name"), body_point(body, "position"))), 201);
  }));

  server.Delete(R"(/api/me/places/(\d+))", guarded([&store, signed_in](const httplib::Request& req,
                                                                     httplib::Response& res) {
    require_same_origin(req);
    store.delete_place(signed_in(req).id, std::stoll(req.matches[1].str()));
    send_json(res, {{"deleted", true}});
  }));

  server.Get("/api/me/trips", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    json trips = json::array();
    for (const TripRecord& t : store.trips(signed_in(req).id)) trips.push_back(trip_json(t));
    send_json(res, {{"trips", trips}});
  }));

  server.Post("/api/me/trips", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    const User user = signed_in(req);
    const json body = body_json(req);
    TripRecord trip;
    trip.mode = body_string(body, "mode");
    trip.from_name = body_string(body, "fromName");
    trip.from = body_point(body, "from");
    trip.to_name = body_string(body, "toName");
    trip.to = body_point(body, "to");
    store.add_trip(user.id, trip);
    send_json(res, {{"saved", true}}, 201);
  }));

  server.Delete("/api/me/trips", guarded([&store, signed_in](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    store.clear_trips(signed_in(req).id);
    send_json(res, {{"deleted", true}});
  }));
}

// ----------------------------------------------------------- assistant

constexpr std::size_t kMaxHistory = 12;
constexpr std::size_t kMaxSavedPlacesForAssistant = 20;

/// The question and what the app sent about its state (see docs/API.md).
AssistantRequest assistant_request(const json& body, const ApiContext& ctx, std::optional<std::int64_t> user_id) {
  AssistantRequest r;
  r.question = body_string(body, "question");
  if (r.question.empty() || r.question.size() > 500) throw BadRequest("'question' must be 1-500 characters");
  r.now = now_unix();
  r.user_id = user_id;

  if (const auto it = body.find("history"); it != body.end()) {
    if (!it->is_array() || it->size() > kMaxHistory) throw BadRequest("'history' must be at most 12 messages");
    for (const json& turn : *it) {
      const std::string role = turn.is_object() ? turn.value("role", std::string{}) : "";
      const auto content = turn.is_object() ? turn.find("content") : turn.end();
      if ((role != "user" && role != "assistant") || content == turn.end() || !content->is_string() ||
          content->get<std::string>().size() > 2000) {
        throw BadRequest("'history' items must be {role: 'user' | 'assistant', content: text up to 2000 characters}");
      }
      r.history.push_back({role, content->get<std::string>()});
    }
  }
  if (const auto it = body.find("utcOffsetMinutes"); it != body.end()) {
    if (!it->is_number_integer() || *it < -720 || *it > 840) throw BadRequest("'utcOffsetMinutes' must be -720..840");
    r.utc_offset_min = it->get<int>();
  }

  std::optional<LatLng> position;
  if (body.contains("position")) position = body_point(body, "position");

  std::optional<ScreenTrip> trip;
  if (const auto it = body.find("trip"); it != body.end() && !it->is_null()) {
    if (!it->is_object()) throw BadRequest("'trip' must be an object");
    ScreenTrip t;
    t.mode = it->value("mode", std::string{});
    if (t.mode != "walk" && t.mode != "drive") throw BadRequest("'trip.mode' must be 'walk' or 'drive'");
    t.from = body_point(*it, "from");
    t.to = body_point(*it, "to");
    t.from_name = checked_name(body_string(*it, "fromName"), "trip.fromName");
    t.to_name = checked_name(body_string(*it, "toName"), "trip.toName");
    t.depart = it->contains("depart") && (*it)["depart"].is_number() ? parse_unix_time((*it)["depart"].dump()) : r.now;
    trip = std::move(t);
  }

  RouteSettings settings;
  if (const auto it = body.find("settings"); it != body.end() && it->is_object()) {
    if (it->contains("shade")) settings.shade = to_string(parse_shade(body_string(*it, "shade")));
    for (const char* key : {"step_free", "dog_safe", "via_water", "avoid_glare", "low_visor"}) {
      if (it->value(key, false)) settings.on.emplace_back(key);
    }
  }

  std::vector<std::pair<std::string, LatLng>> saved;
  if (ctx.users != nullptr && user_id) {
    for (const SavedPlace& p : ctx.users->places(*user_id)) {
      if (saved.size() == kMaxSavedPlacesForAssistant) break;
      saved.emplace_back(p.name, p.position);
    }
  }
  describe_situation(r, ctx.region, position, trip, settings, saved);
  return r;
}

void register_assistant_routes(httplib::Server& server, const ApiContext& ctx) {
  // Each question costs model tokens: 20 an hour per account (burst of 5).
  auto limiter = std::make_shared<RateLimiter>(20.0 / 3600.0, 5.0);
  server.Post("/api/assistant", guarded([&ctx, limiter](const httplib::Request& req, httplib::Response& res) {
    require_same_origin(req);
    std::string who = client_ip(req, ctx.trust_proxy);
    std::optional<std::int64_t> user_id;
    if (ctx.users != nullptr) {
      const auto user = ctx.users->user_for_token(session_token(req));
      if (!user) throw Unauthorized("Sign in to use the trip assistant");
      user_id = user->id;
      who = "user:" + std::to_string(user->id);
    }
    if (!limiter->allow(who)) throw TooManyRequests("You have asked a lot of questions. Try again later.");
    AssistantRequest request = assistant_request(body_json(req), ctx, user_id);

    // Server-sent events: "tool" (a tool is running), "text" (answer text as it
    // streams), then "done" with the whole answer, or "error".
    res.set_header("Cache-Control", "no-store");
    res.set_header("X-Accel-Buffering", "no");  // proxies must not hold the stream back
    res.set_chunked_content_provider(
        "text/event-stream", [&ctx, request = std::move(request)](std::size_t, httplib::DataSink& sink) {
          const auto send = [&sink](const char* event, const json& data) {
            const std::string message = std::string("event: ") + event + "\ndata: " + data.dump() + "\n\n";
            sink.write(message.data(), message.size());
          };
          try {
            const AssistantAnswer answer = ctx.assistant->ask(
                request, {.on_text = [&](std::string_view text) { send("text", {{"text", text}}); },
                          .on_tool = [&](const std::string& tool) { send("tool", {{"name", tool}}); }});
            send("done", {{"answer", answer.text},
                          {"route", answer.route},
                          {"actions", answer.actions},
                          {"toolsUsed", answer.tools_used}});
          } catch (const AssistantError& e) {
            send("error", {{"error", e.what()}});
          }
          sink.done();
          return true;
        });
  }));
}

}  // namespace

void register_api(httplib::Server& server, const ApiContext& ctx, const OfflineDownload& offline) {
  server.Get("/api/health", [](const httplib::Request&, httplib::Response& res) {
    send_json(res, {{"status", "ok"}});
  });

  for (const std::string_view path : kTripEndpoints) {
    server.Get(std::string(path), guarded([&ctx, &offline, path](const httplib::Request& req, httplib::Response& res) {
      json body = *trip_endpoint(ctx, path, req.params);
      if (path == "/api/info") body["offline"] = offline_json(offline);
      send_json(res, body);
    }));
  }
  register_offline_routes(server, offline);

  if (ctx.users != nullptr) register_account_routes(server, ctx);
  if (ctx.assistant != nullptr) register_assistant_routes(server, ctx);
}

}  // namespace umbra::server

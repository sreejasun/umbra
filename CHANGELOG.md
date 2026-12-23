# Changelog

All notable changes to Umbra. Dates are in UTC.

## [Unreleased]

### Added
- **Public deployment** on an Oracle Cloud Always Free VM (`deploy/oracle`): Umbra behind Caddy with
  automatic HTTPS, accounts on a persistent volume, nightly SQLite backups with an integrity check, and
  continuous deployment: `publish.yml` pushes the image to GitHub Container Registry when CI passes on
  `main`, and the VM pulls it within five minutes.
- **Ask Umbra on Groq, and more useful:** streamed answers (server-sent events, with "Planning a
  walk…" progress), chat memory for follow-up questions, awareness of the trip on screen, route
  settings and saved places (passed to the model by name, never as coordinates), local times
  ("6 pm", "tomorrow 7:30"), and five new tools: `find_water`, `save_place`, `set_route_options`,
  `open_screen`, `start_navigation`. `/api/weather` adds pavement temperatures. Tool results reach
  the model already in US units (miles, minutes, °F), so it quotes numbers instead of converting
  them, and walks after dark are described by lighting rather than shade.
- Ask Umbra answers any question (general ones from the model's own knowledge), finds places by kind
  and nearest first ("closest grocery store?"), and always answers on its last round. Search (app and
  assistant) also matches place categories: "supermarket", "clothes", "shopping center".
- `app_help` assistant tool: a guide to every screen, setting, SOS, offline maps and the algorithms, so
  questions about using the app are answered accurately. The chat strips Markdown bold and headings.
  Walk results leave out street lighting in daylight (the model read it as sunshine).
- README: a narrated 90-second demo video under the description.
- **Free-tier capacity, measured on the live VM:** about 8 walk plans/s and 20-25 drive plans/s; the
  free quotas behind it (Groq 100 model calls a day, HERE, Open-Meteo, OpenStreetMap tiles) and how a
  budget raises each. In the README (Free-tier note), the deployment guide and report §4.18.
- README: Ask Umbra screenshot; the phone settings screenshot now shows Offline maps.
- **Technical report** (`docs/REPORT.md`): a research-paper-style write-up of every feature with
  figures, an evaluation on real weather and a user guide. The README is now a summary that links to
  it, led by an evening campus walk; new figures for dog-safe walks, night walks, water stops, best
  time, glare, navigation, SOS and offline maps.
- `tools/evaluate_walks.py`: reproducible evaluation of shade, pavement heat, lighting, water stops,
  glare and latency on 300 random walks with the archived Open-Meteo weather of a chosen day.
- **HERE request limit:** live traffic makes at most `UMBRA_TRAFFIC_LIMIT` requests a month
  (default 4,000, under HERE's free 5,000), at most a day's share per day, counted in a file that
  survives restarts (`UMBRA_TRAFFIC_USAGE`); past it, drives use normal-traffic times.
- **Offline maps:** the trip endpoints compiled to WebAssembly (Emscripten) and run in a Web Worker,
  so drives and shaded walks work with no connection after a 21 MB download in Settings; answers
  are identical to the server's. Server: `/map-data/{name}.json` and `offline` in `/api/info`;
  `scripts/build_wasm.sh`, a CI job and a Docker build stage.
- **Dog-safe walks (pavement heat):** walkway surfaces from OSM, surface temperatures from air
  temperature and sunshine (Open-Meteo global irradiance, with heat kept after sunset), the share of
  each walk on pavement over 125 °F and its hottest surface, and an option to avoid it.
- **Maps-app interface:** full-screen map with a floating search bar, screens with their own URLs
  (place, directions, steps, options, best time, navigation, settings, account, safety, help, about),
  a bottom sheet on phones and a side panel on desktop, 2-3 **route choices** (penalty method for
  drives, shade preferences for walks), Profile & settings with a **light / dark / system theme**,
  Developer mode for the engine statistics, and an Ask Umbra button that also helps find settings.
- README animation comparing Dijkstra and A\* on the same trip.
- Live weather and traffic refresh on background threads, so a slow provider never delays a route.
- **Sun-glare avoidance for drivers** (3× cost for minutes into a low sun, a 35° setting for drivers
  whose visor doesn't shade their eyes) and departure times for drives.
- **Safety:** opt-in danger phrase (speech recognition) and SOS button with a 10-second countdown,
  then a prefilled text of your location to your emergency contact and one-tap calling (contact or 911).
- JavaScript unit tests (Node's test runner), run by `ctest` and CI.
- **Live traffic** (HERE Traffic v7, optional API key): flow for the whole map refreshed every
  15 minutes and matched onto road edges by position and direction; drive times include it.
- **Weather-aware driving:** FHWA road-weather speed reductions for rain, heavy rain, snow and fog,
  and **sun-glare warnings** when a leg heads into a low sun.
- **Accounts** (SQLite + libsodium): sign-up/sign-in, saved places, recent trips, data export and
  account deletion.
- **Trip assistant** "Ask Umbra" (xAI Grok, optional API key) that plans with Umbra's own engine
  through five tools.
- **Best time to leave:** the same walk at up to 16 departure times with shade, feels-like
  temperature and comfort.
- **Heat-relief stops:** "Stop for water" routes via the drinking fountain that adds the least
  cost (two multi-source Dijkstra runs).
- **Step-free walks** (no stairs) and **lit streets after dark**.
- **Live navigation with voice:** follow-me map, spoken turns, automatic re-routing.
- **Security hardening:** per-IP rate limits, Content-Security-Policy and other headers, CSRF
  protection, request size and time limits.
- Directions to ASU buildings (entrances via multi-target search), live weather (Open-Meteo),
  installable web app (PWA), Dockerfile, CodeQL and Dependabot.

### Fixed
- A push could fail CI, and skip publishing the image, when GitHub never assigned a macOS runner (the
  job is cancelled without running a step, which `continue-on-error` does not cover). The macOS build
  moved to its own workflow (`macos.yml`), weekly and on demand; CI builds and tests on Linux.
- On iPhone, tapping a text box (search, sign-in, settings, Ask Umbra) no longer zooms the whole app
  in: text boxes use a 16 px font, the size below which Safari zooms on focus.
- Directions to a new place without a start no longer show the previous trip's routes, weather and
  departure time: leaving a trip empties the route panel and resets the time to "Leave now".
- Docs claimed a shade-aware walk takes 15–20 ms; measured, it is about 40 ms median for a 1.7 km walk.
- Two GCC 15 warnings in the tests (a dangling `else` around a GoogleTest macro, a possible null
  dereference GCC could not rule out); GoogleTest's own warnings are silenced for its targets only.
- Switching between Drive and Walk no longer starts the walk from the drive route's road: the points
  you choose (your location, a map click) are kept, and each mode snaps them to its own network.
  A dotted line links your point to the route where they differ.
- Emergency alerts take a fresh, high-accuracy location fix (started when the countdown starts)
  instead of reusing the last known position, which could be stale.

### Changed
- `CONTRIBUTING.md` and `SECURITY.md` moved into `.github/` (GitHub still shows them), leaving the
  top level to the build, licence, changelog and README.
- The app's name, page title and description lead with shade ("Shadiest walks. Fastest drives."),
  matching the README.
- The assistant uses Groq's Chat Completions API (`GROQ_API_KEY`, `UMBRA_GROQ_MODEL`,
  `UMBRA_GROQ_REASONING`, `UMBRA_GROQ_URL`) instead of xAI (`XAI_API_KEY`, `UMBRA_XAI_*` are gone).
  `/api/assistant` now streams `text/event-stream`.
- On desktop, Ask Umbra opens as a chat window in the top-right corner instead of the left panel,
  and the route is re-framed beside it; the round buttons and SOS move to its left.
- CI: the Clang AddressSanitizer + UBSan build runs on Linux, and the macOS build is informative only,
  because GitHub's hosted macOS runners were often unavailable and failed runs that never started.
- CI: any compiler warning now fails the build; one retry for transient dependency downloads;
  superseded runs are cancelled; read-only permissions and job time limits; actions updated
  (checkout v7, setup-node v7, CodeQL v4) off the deprecated Node.js 20; Dependabot groups action
  updates into one pull request.
- Removed unused code: `SearchIndex::vocabulary_size()`, `TripAssistant::model()`,
  `WeatherService::location()`, `api.exportUrl` and three unused element ids.
- The trip endpoints moved into an HTTP-free library (`umbra_query`, `trip_endpoint()`) shared by
  the server and the offline engine; the CSP allows `'wasm-unsafe-eval'` (WebAssembly only).
- The HTTP layer is split into a shared query layer used by both the API and the assistant.
- Weather and traffic share one cache (`CachedResource`) with refresh, back-off and max age.

## [1.0.0]

- Dijkstra / A\* on a CSR graph with an indexed heap, SCC pruning, spatial index, search index,
  turn-by-turn directions, shade-aware walking (NOAA sun, building/tree shadows) and the web UI.

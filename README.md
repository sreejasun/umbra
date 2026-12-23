# Umbra

### Shadiest walks. Fastest drives.

*Umbra* (Latin for "shadow") is a C++20 routing engine and web app for Tempe, Arizona, built on real
OpenStreetMap data. Its main purpose is **walking in the desert heat**: it plans walks that stay in the
shadows of 15,000+ real buildings and trees for the time you leave, keep you (and your dog) off pavement
hot enough to burn, prefer lit streets after dark, and tell you the best time to go. It also plans
drives around live traffic, bad weather and a low sun in your eyes. It installs on a phone, speaks
turn-by-turn directions, works **with no connection** by running the same C++ engine on the phone as
WebAssembly, and answers questions in plain English.

https://github.com/user-attachments/assets/156379cd-28fe-4f74-8b06-0b90fa6c4543

[![CI](../../actions/workflows/ci.yml/badge.svg)](../../actions/workflows/ci.yml)
[![CodeQL](../../actions/workflows/codeql.yml/badge.svg)](../../actions/workflows/codeql.yml)
![C++20](https://img.shields.io/badge/C%2B%2B-20-00599C?logo=cplusplus)
![CMake](https://img.shields.io/badge/build-CMake-064F8C?logo=cmake)
![Data](https://img.shields.io/badge/data-OpenStreetMap-7EBC6F?logo=openstreetmap)

![A shade-aware walk from Lattie F. Coor Hall to the Biodesign Institute at 6 PM on a 113 °F evening: purple stretches are in building and tree shadow, orange ones in sun; the balanced route is 61 % shaded against 39 % for the shortest](docs/images/walk-evening.jpg)

*6:00 PM, 1 August 2026, 113 °F: from Coor Hall to the Biodesign Institute the balanced route is
**61 %** in shade with **12 %** on pavement over 125 °F, against 39 % and 32 % for the shortest walk,
for the same 0.5 mi. Evening shadows are drawn in purple.*

> **Full documentation:** the [technical report](docs/REPORT.md) describes every feature, the models
> and algorithms behind them, a measured evaluation and a step-by-step user guide.
>
> **Try it:** a hosted instance runs on a free cloud server and installs on a phone from the browser.
> The link is private: contact me through [my GitHub profile](https://github.com/sreejasun) to get it.

## Features

| | |
|---|---|
| **Walk in shade** | Exact shadows from real buildings and trees for any date and time, traded against distance with three preferences (*Shortest*, *Balanced shade*, *Most shade*). Live weather sets how much shade is worth and rates the walk *pleasant* to *dangerous*. |
| **Dog-safe pavement** | Every walk reports the share on pavement over 125 °F, hot enough to burn skin and paws, and the hottest surface; **Dog-safe** steers around it. |
| **Plan around the heat** | **Best time to leave** compares up to 16 departures; **stop for water** routes via the fountain that adds the least; **step-free** avoids stairs; after dark, walks prefer **lit streets**. |
| **ASU buildings** | 194 buildings by name or code (*Hayden Library*, *COOR*, *MU*); routes end at the entrance that is quickest to reach. |
| **Navigation** | Follow-me navigation with **spoken turns** and automatic re-routing. |
| **Safety** | A spoken **danger phrase** or the **SOS** button starts a 10-second cancellable countdown, then texts your emergency contact your current location and offers a one-tap call. |
| **Drive** | Fastest or shortest routes with **live traffic** (HERE), **rain, fog and snow slowdowns** (FHWA) and **sun-glare avoidance**; 2–3 route choices. |
| **Offline maps** | Download Tempe (21 MB), then plan walks and drives with no connection on the same engine, compiled to WebAssembly. |
| **Ask Umbra** | A chat assistant (Groq) that plans trips by calling Umbra's own engine (*"Is it too hot for my dog right now?"*), explains the app, can change settings, and answers general questions. |
| **Accounts** | Optional: saved places and recent trips, with export and deletion. Light, dark or system theme. |

<p align="center">
  <img src="docs/images/dog-off.jpg" alt="Without the dog-safe option, 19 % of the balanced walk is on pavement over 125 °F" width="49%">
  <img src="docs/images/dog-safe.jpg" alt="With Dog-safe, the same walk has 3 % on pavement over 125 °F" width="49%">
</p>

*Dog-safe at 6 PM: Memorial Union → Biodesign Institute, 19 % → 3 % of the walk on pavement over 125 °F.*

<p align="center">
  <img src="docs/images/mobile.jpg" alt="Phone: the evening walk with three shade choices in a bottom sheet" width="260">
  &nbsp;
  <img src="docs/images/navigation.jpg" alt="Phone: spoken turn-by-turn navigation" width="260">
  &nbsp;
  <img src="docs/images/sos-countdown.jpg" alt="Phone: the SOS countdown before alerting the emergency contact" width="260">
</p>

![A walk at 9 PM in the dark theme that keeps to lit streets](docs/images/walk-night.jpg)

## Results

Measured on 300 random walks across ASU and downtown Tempe with the real weather of 1 August 2026
(details and more tables in the [report](docs/REPORT.md#5-evaluation)):

| | |
|---|---|
| Shade at 6 PM, balanced vs shortest walk | **20.8 % → 36.1 %** of the walk, median **+1.9 %** distance |
| Metres walked in direct sun at 6 PM | **−18.2 %** |
| Metres on pavement over 125 °F with Dog-safe | **−59 %** |
| Share on lit streets at 9 PM | **34.4 % → 62.9 %** |
| Drive search (A\*, 500 random trips) | **0.57 ms** average, 41 % fewer nodes than Dijkstra |
| Shade-aware walk (exact shadows) | ≈ 40 ms median; one process serves ~320 walks/s or ~2,150 drives/s |
| Tests | 191 GoogleTest + 17 JavaScript tests, under ASan + UBSan, in CI with GCC and Clang |

## Under the hood

- **Algorithms from scratch:** Dijkstra and A\* on a hand-written indexed binary min-heap, generalised
  to multi-source / multi-target search; penalty-method alternatives; Kosaraju's SCC; a CSR graph;
  uniform-grid spatial indexes; an inverted-index search engine with typo tolerance; an Amanatides–Woo
  grid traversal for shadow rays. No graph or geometry libraries.
- **Physics:** NOAA solar position, exact prism shadow tests, a Meinel clear-sky model for sun
  strength, a surface energy balance for pavement temperature, NWS heat-index comfort, FHWA weather
  speed factors.
- **Backend:** C++20 HTTP server with SQLite + libsodium accounts, live data refreshed on background
  threads, a monthly request budget that keeps paid APIs in their free plans, a streamed LLM
  tool-calling loop, rate limiting and a strict Content-Security-Policy.
- **One engine, two targets:** the trip endpoints build natively for the server and with Emscripten
  into a 507 KB WebAssembly module that gives byte-identical routes on the phone.

## Quick start

**Prerequisites:** macOS or Linux, a C++20 compiler (Clang ≥ 14 or GCC ≥ 11), CMake ≥ 3.25, Ninja,
libsodium, SQLite and libcurl.

```bash
brew install cmake ninja libsodium                       # macOS (SQLite and libcurl ship with it)
sudo apt install g++ cmake ninja-build pkg-config \
  libcurl4-openssl-dev libsqlite3-dev libsodium-dev       # Debian / Ubuntu

cmake --preset release && cmake --build --preset release && ctest --preset release
./build/release/umbra_server                             # open http://127.0.0.1:8080
```

Other dependencies (nlohmann/json, cpp-httplib, GoogleTest) are fetched at pinned versions.
`--preset debug` builds with AddressSanitizer + UBSan. `scripts/build_wasm.sh` builds the offline
engine. With Node ≥ 20 installed, `ctest` also runs the web tests (or `npm test`). To reproduce the
evaluation: `./build/release/umbra_bench data/tempe.osm.json 500` and `python3 tools/evaluate_walks.py`.

### API keys

**None are required.** Map data is bundled, and map tiles and weather need no key. Two optional
features need your own key in `.env` (git-ignored; see [.env.example](.env.example)):

| Variable | Enables | Where to get it |
|---|---|---|
| `HERE_API_KEY` | Live traffic | [HERE platform](https://platform.here.com) → REST API key. Umbra makes at most `UMBRA_TRAFFIC_LIMIT` requests a month (default 4,000, under the free 5,000) |
| `GROQ_API_KEY` | Ask Umbra | [Groq console](https://console.groq.com/keys) (free tier with per-minute limits) |

Without them the server hides those features.

### Phone, hosting and other cities

Run it on a phone through an HTTPS tunnel and **Add to Home Screen** (iPhone) or **Install app**
(Android). The `Dockerfile` runs on any HTTPS container platform; the public instance runs free on
an Oracle Cloud VM and updates itself within minutes of each green push to `main`. See
[docs/DEPLOYMENT.md](docs/DEPLOYMENT.md). `scripts/fetch_all.sh` downloads the same data for any other
city's bounding box ([report §6.1](docs/REPORT.md#61-installation)).

## Project structure

```
├── include/umbra/          Public headers of the core and storage libraries
├── src/
│   ├── core/               Graph, heap, search, geometry, sun, shade, weather, traffic
│   ├── io/                 OpenStreetMap loaders (roads, places, campus, water, shade)
│   ├── service/            RouteService (snap, search, directions), WalkPlanner, SearchIndex
│   ├── storage/            UserStore: SQLite + libsodium accounts
│   ├── server/             HTTP API, trip endpoints and queries, assistant, security, config, main
│   └── offline/            OfflineEngine and its WebAssembly entry points
├── web/                    Web app: HTML, CSS, ES modules, manifest, service worker, icons
├── tests/                  GoogleTest suite (191 cases), web/ unit tests (Node, 17), hand-written fixtures
├── tools/                  benchmark.cpp (Dijkstra vs A*), evaluate_walks.py (shade evaluation)
├── scripts/                fetch_all.sh, per-dataset Overpass scripts, build_wasm.sh
├── deploy/oracle/          Public instance: Docker Compose + Caddy (HTTPS), auto-update and backup timers
├── data/                   Bundled Tempe extracts (ODbL)
├── docs/                   REPORT, ARCHITECTURE, API, DEPLOYMENT, images
├── cmake/                  Dependencies, warnings, FindSodium
├── .github/                CI, image publishing, CodeQL, Dependabot; contributing and security guides
└── Dockerfile              Production image (non-root, volume for accounts)
```

## Documentation

| Document | Contents |
|---|---|
| [**Technical report**](docs/REPORT.md) | The full write-up: motivation, methods for every feature with figures, evaluation and metrics, user guide, limitations |
| [Architecture](docs/ARCHITECTURE.md) | Design notes, data structures, security model and testing strategy |
| [API](docs/API.md) | Every HTTP endpoint |
| [Deployment](docs/DEPLOYMENT.md) | Phones, hosting and capacity |

## Free-tier note

The hosted instance runs entirely on free tiers, sized for a handful of testers:

| Part | Service (free tier) | Limit that matters |
|---|---|---|
| Server | Oracle Cloud Always Free VM (1 GB RAM, a fraction of one CPU) | Measured about 8 walk plans/s and 23 drive plans/s: plenty for a few dozen people at once |
| Ask Umbra | Groq API | 100 model calls a day for everyone, about 16-50 questions (each takes 2-6 calls) |
| Live traffic | HERE | 5,000 requests a month; capped at 3,500 and shared by all users (one refresh every 15 min) |
| Weather | Open-Meteo | Free for non-commercial use; one refresh every 10 min for everyone |
| HTTPS, images, CI | Caddy + Let's Encrypt, GitHub Container Registry, GitHub Actions | Free for a public repository |
| Map tiles | OpenStreetMap | Fine for light use; heavy traffic needs a tile provider |

None of these limits is in the code: with a budget, a larger VM (throughput grows with CPU cores; an
8-core laptop plans about 320 walks/s), a paid Groq or HERE plan and a tile provider raise each one.
Details in [Deployment](docs/DEPLOYMENT.md#5-capacity) and [report §4.18](docs/REPORT.md#418-deployment-and-operations).

## Acknowledgements

- Map data and tiles © [OpenStreetMap contributors](https://www.openstreetmap.org/copyright), ODbL.
- Weather data by [Open-Meteo.com](https://open-meteo.com/), CC BY 4.0. Traffic data © HERE.
- [cpp-httplib](https://github.com/yhirose/cpp-httplib), [nlohmann/json](https://github.com/nlohmann/json),
  [GoogleTest](https://github.com/google/googletest), [libsodium](https://libsodium.org),
  [SQLite](https://sqlite.org), [libcurl](https://curl.se), [Leaflet](https://leafletjs.com).

## License

Code is released under the [MIT License](LICENSE). The bundled map data is licensed separately under
the [ODbL](data/README.md). See also [SECURITY.md](.github/SECURITY.md), [CONTRIBUTING.md](.github/CONTRIBUTING.md)
and [CHANGELOG.md](CHANGELOG.md).

---

For the detailed explanation of every feature, the evaluation and a complete user guide, read the
**[Umbra technical report](docs/REPORT.md)**.

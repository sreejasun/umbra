# Umbra: Shade-, Heat- and Light-Aware Pedestrian Routing for a Desert City

**Technical report** · December 2026 · Source code: [github.com/sreejasun/umbra](https://github.com/sreejasun/umbra)

---

## Abstract

Walking in a hot desert city is a thermal-exposure problem as much as a distance problem, yet
mainstream navigation services minimise distance or time and treat every metre of sidewalk as
equivalent. This report presents **Umbra**, a routing engine and web application for Tempe, Arizona,
that plans walks which keep pedestrians in building and tree shadows, away from pavement hot enough to
burn skin and paws, and on lit streets after dark, while also planning drives that account for live
traffic, road weather and low-sun glare. Umbra computes shadows exactly from 15,685 building
footprints and 1,822 trees for the sun position at the departure time, scales the value of shade by the
forecast direct-beam strength, and estimates pavement surface temperatures with a steady-state energy
balance driven by forecast irradiance. All search algorithms, data structures and models are
implemented from first principles in C++20; the same engine runs on the server and, compiled to
WebAssembly, on the user's phone without a connection. An evaluation on 300 random walks across the
Arizona State University (ASU) campus and downtown Tempe, using the archived weather of a real
113 °F evening (1 August 2026), shows that at 6 pm the balanced shade preference raises the shaded
share of a walk from 20.8 % to 36.1 % for a median 1.9 % extra distance, reduces metres walked in direct
sun by 18.2 %, and that the dog-safe option reduces metres on pavement above 125 °F by 59 %. A drive
search takes 0.57 ms on average with A\*, and the system is verified by 191 C++ and 17 JavaScript
tests, including property tests against reference algorithms, under AddressSanitizer and
UndefinedBehaviorSanitizer.

---

## Contents

1. [Introduction](#1-introduction)
   1. [Motivation](#11-motivation)
   2. [Objectives](#12-objectives)
   3. [Contributions](#13-contributions)
2. [Background and related work](#2-background-and-related-work)
3. [System overview](#3-system-overview)
   1. [Architecture](#31-architecture)
   2. [Data](#32-data)
4. [Methods](#4-methods)
   1. [Road and pedestrian graphs](#41-road-and-pedestrian-graphs)
   2. [Shortest-path search](#42-shortest-path-search)
   3. [Buildings and entrances](#43-buildings-and-entrances)
   4. [Solar position and the shadow model](#44-solar-position-and-the-shadow-model)
   5. [Shade-aware cost function](#45-shade-aware-cost-function)
   6. [Live weather and walk comfort](#46-live-weather-and-walk-comfort)
   7. [Pavement heat and dog-safe walks](#47-pavement-heat-and-dog-safe-walks)
   8. [Walking after dark](#48-walking-after-dark)
   9. [Water stops, step-free walks and the best time to leave](#49-water-stops-step-free-walks-and-the-best-time-to-leave)
   10. [Driving: traffic, road weather and sun glare](#410-driving-traffic-road-weather-and-sun-glare)
   11. [Route choices](#411-route-choices)
   12. [Place search](#412-place-search)
   13. [Directions and navigation](#413-directions-and-navigation)
   14. [Emergency features](#414-emergency-features)
   15. [Offline routing with WebAssembly](#415-offline-routing-with-webassembly)
   16. [Ask Umbra: a tool-using assistant](#416-ask-umbra-a-tool-using-assistant)
   17. [Accounts, security and privacy](#417-accounts-security-and-privacy)
   18. [Deployment and operations](#418-deployment-and-operations)
5. [Evaluation](#5-evaluation)
   1. [Experimental setup](#51-experimental-setup)
   2. [Shade by time of day](#52-shade-by-time-of-day)
   3. [Sun exposure and the cost of shade](#53-sun-exposure-and-the-cost-of-shade)
   4. [Pavement heat](#54-pavement-heat)
   5. [Lighting, water stops and glare](#55-lighting-water-stops-and-glare)
   6. [Computational performance](#56-computational-performance)
   7. [Correctness and software quality](#57-correctness-and-software-quality)
   8. [Assistant behaviour](#58-assistant-behaviour)
   9. [Summary of metrics](#59-summary-of-metrics)
6. [User guide](#6-user-guide)
   1. [Installation](#61-installation)
   2. [Planning a walk](#62-planning-a-walk)
   3. [Route options](#63-route-options)
   4. [Navigation](#64-navigation)
   5. [Emergency setup and SOS](#65-emergency-setup-and-sos)
   6. [Offline maps](#66-offline-maps)
   7. [Ask Umbra](#67-ask-umbra)
   8. [Accounts, appearance and developer mode](#68-accounts-appearance-and-developer-mode)
   9. [Driving](#69-driving)
7. [Limitations and threats to validity](#7-limitations-and-threats-to-validity)
8. [Future work](#8-future-work)
9. [Conclusion](#9-conclusion)
10. [References](#10-references)
11. [Appendix A: Reproducing the results](#appendix-a-reproducing-the-results)

---

## 1. Introduction

### 1.1 Motivation

Summer afternoons in the Phoenix metropolitan area regularly exceed 110 °F (43 °C), and heat is the
leading weather-related cause of death in Maricopa County, which recorded 645 heat-caused deaths in
2023 [1]. People who walk, including the tens of thousands of students on ASU's Tempe campus, have
two practical defences: shade and timing. Shade lowers the mean radiant temperature a pedestrian
experiences far more than it lowers air temperature [2], and the hottest surfaces cool sharply once the
sun is low. Pavement in full sun can exceed 160 °F, well above the roughly 125 °F at which skin and
animal paws burn within about a minute [3].

General-purpose navigation services do not model any of this: a walk from one ASU building to
another is planned by distance, regardless of whether it runs along a shaded arcade or an exposed
parking lot. Umbra's name, Latin for *shadow*, states its objective: to make shade, heat and light
first-class quantities in route planning.

![Shade-aware walk from Lattie F. Coor Hall to the Biodesign Institute at 6:00 PM on 1 August 2026 (113 °F). Purple stretches are in building or tree shadow, orange ones in sun; the shortest route is grey.](images/walk-evening.jpg)

*Figure 1. A walk between two ASU buildings at 6:00 PM on 1 August 2026, with the real weather of that
evening (113 °F, feels like 109 °F, clear sky; the sun 16.7° above the west-north-western horizon).
The balanced shade route (0.5 mi, 61 % in shade, 12 % on pavement over 125 °F) is preferred to the
shortest route (0.5 mi, 39 % in shade, 32 % on pavement over 125 °F). Long evening shadows are drawn on
the map in purple.*

### 1.2 Objectives

1. **Walks** that trade distance against sun exposure, using exact shadows for the time of departure
   and the forecast strength of direct sunlight.
2. **Heat safety**: comfort ratings from the forecast, pavement temperatures, an option that avoids
   pavement hot enough to burn a dog's paws, drinking-fountain stops, and a recommendation of when to
   leave.
3. **Night safety**: prefer lit streets after dark, and an emergency feature that sends the user's
   current location to a contact.
4. **Drives** that account for live traffic, rain, fog and snow, and the low sun in a driver's eyes.
5. **Accessibility of the result**: a maps-style web application that installs on a phone, speaks
   directions, works without a connection, and answers questions in plain English.
6. **Engineering quality**: algorithms and data structures written from scratch, measured, and tested
   against reference implementations.

### 1.3 Contributions

* An exact, grid-accelerated **shadow test** for building prisms and tree crowns, evaluated lazily
  inside the search so that only relaxed edges pay for it (Section 4.4).
* A **weather-scaled shade cost** that collapses to the shortest walk when there are no shadows
  (Section 4.5), and a **pavement-temperature model** that drives a dog-safe routing option
  (Section 4.7).
* A **multi-source / multi-target** formulation of Dijkstra and A\* that routes to the quickest of a
  building's entrances in one search, and finds the best water stop with two searches instead of one
  per fountain (Sections 4.2, 4.3 and 4.9).
* A **single engine for two targets**: the same C++ trip endpoints serve HTTP and run as WebAssembly in
  the browser, returning byte-identical routes (Section 4.15).
* A **tool-using assistant** in which a language model plans trips only by calling the engine, and
  never sees the user's coordinates (Section 4.16).
* A **reproducible evaluation** on real weather, published with the code (Section 5, Appendix A).

---

## 2. Background and related work

**Shortest paths.** Dijkstra's algorithm [4] computes single-source shortest paths with non-negative
weights; A\* [5] adds an admissible heuristic that, when consistent, settles each node at most once and
returns the same optimal cost while exploring fewer nodes. Production road routers add preprocessing
such as Contraction Hierarchies [6] to reach continental scale; for a city of 13,000 intersections the
plain algorithms answer in under a millisecond (Section 5.6), which leaves room for per-request,
time-dependent costs such as shade that would invalidate a precomputed hierarchy.

**Alternative routes.** The penalty method, which re-runs the search after raising the cost of the
edges already used and filters candidates by stretch and overlap, is a standard way to produce
"meaningfully different" alternatives [7].

**Urban shade and thermal comfort.** Studies at ASU have quantified how much shade lowers the mean
radiant temperature experienced by pedestrians in Tempe and how strongly it depends on the shade
source [2]. Shade-aware routing has been explored in research prototypes and city projects, typically
with precomputed shade maps for fixed times; Umbra instead computes shadows for the exact departure
time on demand and combines them with forecast irradiance.

**Solar geometry and irradiance.** Umbra implements the NOAA Solar Calculator algorithm [8] for the
sun's position and the Meinel clear-sky model [9] for the direct beam expected under a cloudless sky.
Shadow queries traverse a uniform grid with the Amanatides–Woo algorithm [10].

**Road weather and heat.** Free-flow speed reductions under rain, snow and fog follow the US Federal
Highway Administration's Road Weather Management Program [11]; walk comfort uses the US National
Weather Service heat-index categories [12].

---

## 3. System overview

### 3.1 Architecture

```mermaid
flowchart LR
    OSM[(OpenStreetMap<br/>Overpass JSON)] --> Loader[OSM loaders]
    Loader --> Graph[CSR road graph<br/>SCC-pruned]
    Loader --> WalkG[Pedestrian graph<br/>stairs · lighting · surface]
    Loader --> Shade[Shade map<br/>buildings + trees]
    Loader --> Text[Search index<br/>places · buildings]
    Graph --> Drive[Drive queries<br/>Dijkstra / A*]
    WalkG --> Walk[Walk planner<br/>sun · heat · light · stops]
    Shade --> Walk
    Meteo[(Open-Meteo)] --> Cache[Cached live feeds<br/>refresh · back-off]
    HERE[(HERE traffic)] --> Budget[Monthly request budget] --> Cache
    Cache --> Drive
    Cache --> Walk
    Drive --> API[HTTP API<br/>rate limits · CSP]
    Walk --> API
    Text --> API
    DB[(SQLite<br/>accounts)] --> API
    API --> Agent[Assistant<br/>Groq tool calls, streamed]
    Agent --> Drive
    Agent --> Walk
    API --> UI[Web app / PWA<br/>Leaflet]
    Drive -. same code, WebAssembly .-> UI
    Walk -. same code, WebAssembly .-> UI
```

*Figure 2. Components. Map data is loaded once at start-up into immutable structures shared by all
request threads; live feeds are cached snapshots refreshed in the background.*

The system has four layers. A **core library** (graph, heap, search, geometry, solar model, shadow
map, weather and traffic models) has no I/O. A **query library** (`umbra_query`) implements every
read-only trip endpoint without HTTP, so it can be compiled both into the server and to WebAssembly. A
**server** (cpp-httplib) adds HTTP, accounts (SQLite and libsodium), rate limiting, security headers,
live data and the assistant. The **web application** is plain ES modules with no build step: a
full-screen Leaflet map with a search bar, screens addressed by URL, a bottom sheet on phones and a
side panel on desktop.

### 3.2 Data

All data is real and public. Table 1 lists the Tempe extract bundled with the code.

*Table 1. Data used by Umbra for Tempe, Arizona.*

| Data | Source | Size |
|---|---|---|
| Road network | OpenStreetMap (Overpass API) | 2,284 ways → 13,025 intersections and shape points, 23,627 directed road segments (largest strongly connected component of 13,696 nodes) |
| Pedestrian network | OpenStreetMap | 62,936 nodes; lighting tagged on 11 % of 14,555 ways, surface material on 56 %; 94 ways of stairs |
| Shade casters | OpenStreetMap | 15,685 building footprints, 1,822 trees |
| Campus buildings | OpenStreetMap | 194 ASU buildings (34 with an official code such as *COOR*, 16 with mapped entrances) |
| Places | OpenStreetMap | 2,998 searchable places, streets and intersections |
| Drinking water | OpenStreetMap | 15 fountains and bottle fillers |
| Weather | Open-Meteo forecast (live), archive (evaluation) | hourly, 7 days ahead, for the map's centre |
| Traffic | HERE Traffic API v7 (optional key) | flow for the whole map, every 15 minutes |

The server loads the road network in 161 ms and the pedestrian network, shade casters and water stops
in 728 ms on a 2020 laptop (Intel Core i5-1038NG7). Other cities are supported by fetching the same
data for a different bounding box (Section 6.1).

---

## 4. Methods

### 4.1 Road and pedestrian graphs

Nodes are OpenStreetMap nodes on routable ways, including shape points, so that route geometry follows
real curvature. Edges are directed; one-way streets, roundabouts and motorways yield a single edge in
the legal direction. Each edge stores its length, free-flow time (from the speed limit or a
road-class default) and an interned street name. The graph is stored in **compressed sparse row** form,
built with a counting sort in O(V + E): one allocation, and a node's neighbours are contiguous in
memory.

Because an extract clipped to a bounding box contains dead ends and one-way fragments from which no
route exists, the loader keeps only the **largest strongly connected component**, computed with
Kosaraju's algorithm using iterative depth-first search; for Tempe this keeps 13,025 of 13,696 nodes.

The pedestrian graph is built from sidewalks, footways, paths, crossings, steps, cycleways where
walking is allowed, and ordinary streets; freeways and private ways are excluded and one-way
restrictions do not apply. Walking speed is 5 km/h (2.5 km/h on stairs). Edge flags record covered
ways (always shaded), stairs, lighting (lit, unlit or unknown) and the surface material in three bits
(concrete, asphalt, pavers, unpaved, grass or wood, from `surface=*` or, when untagged, the US default
for the way type).

### 4.2 Shortest-path search

Dijkstra and A\* share one loop over an **indexed binary min-heap with decrease-key**: a position table
maps each node to its slot in the heap array, so `decrease_key` is O(log V). Ties break by node id,
which keeps results identical across platforms. For distance, A\* uses the great-circle distance to
the target; for time, that distance divided by the network's top speed (about 105 km/h). Both
heuristics are admissible and consistent, so A\* returns the same optimal cost as Dijkstra, which the
benchmark and a randomised test verify on every run.

The search is generalised to **sets of sources and targets**: every source enters the heap at cost
zero (a virtual super-source) and the search stops at the first target settled, which is the cheapest
source–target pair. For A\*, the heuristic becomes the distance to the *nearest* target; the minimum
of consistent heuristics is consistent, so optimality is preserved. One search replaces |S| × |T|
point-to-point queries.

![Dijkstra and A* on the same trip: Dijkstra explores outward in every direction while A* heads for the destination](images/dijkstra-vs-astar.gif)

*Figure 3. The same trip (ASU → Tempe Marketplace, shortest distance) searched by both algorithms,
recorded from the application's developer mode. Dijkstra settles 11,741 nodes; A\* settles 2,511
(79 % fewer). Both return a route of 4.94 km.*

### 4.3 Buildings and entrances

Campus buildings are read from university grounds in OpenStreetMap. A building's centroid determines
its campus by an even-odd point-in-polygon test; its official code (*COOR*), alternative names and the
campus's short name (*ASU*) become search keywords. **Access points** are the outline vertices tagged
as public entrances; a building with no mapped entrance gets twelve points spread along its outline.
All access points become targets of one multi-target search (Section 4.2), so a route ends at the
door that is quickest to reach and starts from the best exit.

![A walk from the Memorial Union to Hayden Library in the evening, ending at the library's mapped entrance](images/walk-building.jpg)

*Figure 4. A walk to Hayden Library ends at its mapped entrance rather than at the building's
centroid; in the evening the route prefers lit ways.*

### 4.4 Solar position and the shadow model

The sun's elevation and azimuth for any time are computed with the NOAA Solar Calculator algorithm [8]
(Julian century, mean longitude and anomaly, equation of centre, obliquity, declination, equation of
time, hour angle, with an atmospheric refraction correction). Tests check the solstice-noon elevations
for Tempe (80° in June, 33° in December) and the sun's side of the sky in the morning and afternoon.

Buildings are modelled as vertical prisms of height *h*. With **d** the horizontal unit vector toward
the sun and *e* its elevation, a ground point **P** is in shadow if and only if the segment

  **P** → **P** + **d** · *h* / tan *e*

intersects the footprint, because along that segment the sun ray rises from 0 to *h*. The test is exact
for non-convex footprints. Trees are crowns of radius *r* at about 0.65 of the tree's height; **P** is
shaded if **P** + **d** · (crown height / tan *e*) lies within *r* of a trunk.

Footprints are registered in a uniform 40 m grid. A query walks only the cells the shadow segment
crosses (the Amanatides–Woo traversal [10]), tests bounding boxes, and only then runs the exact
segment–polygon test. Shadows are capped at 250 m, and below 2° of elevation the whole city counts as
shaded. Fewer than 3 % of Tempe's buildings have a mapped height, so heights are estimated from the
number of levels (3.3 m each), the building type (a house 4.5 m, apartments 10 m, a university
building 12 m) or the footprint area.

![The same shaded walk in the dark theme, with building shadows on the map](images/walk-shadows-dark.jpg)

*Figure 5. Building shadows are drawn on the map for the departure time (dark theme).*

### 4.5 Shade-aware cost function

Each edge is sampled every 5 m; its **sun exposure** *x* is the fraction of samples in direct sun. The
walk minimises

  cost(edge) = length × (1 + *p* × *s* × *x*)

where *p* is the shade preference (0 for *Shortest*, 1.5 for *Balanced*, 5 for *Most shade*, so that a
metre in full sun costs 1, 2.5 or 6 metres) and *s* is the **sun strength** (Section 4.6). Exposure is
computed lazily inside the search's cost callback and memoised per request, so only edges that the
search actually relaxes pay for shadow tests. Since cost ≥ length, the straight-line distance remains
an admissible A\* heuristic. The response returns the preferred walk and the plain shortest walk,
split into shaded and sunny runs for drawing, and up to three route choices (one per preference)
when their paths differ.

![A shade-aware walk across ASU at 3 PM in July; indigo stretches are in building shadow, orange ones in sun](images/walk-shade.jpg)

*Figure 6. At 3 PM in July the sun is 56° high in the west and shadows are short; the balanced route
uses the east sides of north–south streets. Section 5.2 quantifies how the attainable shade varies over
the day.*

### 4.6 Live weather and walk comfort

The server fetches an hourly forecast for the map's centre from Open-Meteo every 10 minutes (air and
apparent temperature, cloud cover, precipitation, weather code, wind, UV index, direct normal
irradiance and global horizontal irradiance). A cache shared by all requests refreshes on a background
thread, so a slow provider never delays a route; after a failure it backs off and keeps serving the
previous forecast for up to three hours. Values for the departure time are interpolated linearly
between hours.

The **sun strength** is the forecast direct normal irradiance divided by the clear-sky beam from the
Meinel model [9], 1353 × 0.7^(AM^0.678) W/m² with air mass AM = 1 / sin *e*, clamped to [0, 1]. Under
thin cloud the planner accepts less detour for shade; under an overcast sky, where there are no
shadows, the shade-aware walk becomes the shortest walk.

**Walk comfort** follows the National Weather Service heat-index bands [12]: *dangerous* from a
feels-like 103 °F or in thunderstorms; *caution* from 90 °F or in rain, snow, cold or strong wind;
*fair* from 80 °F, in chilly weather, fog or a high UV index; otherwise *pleasant*. Each walk shows the
rating with advice (Figure 1: "Dangerous heat. Avoid long walks: stay in the shade, carry water and
take breaks indoors.").

### 4.7 Pavement heat and dog-safe walks

Each surface's temperature is estimated with a steady-state energy balance in which absorbed sunshine
equals the heat lost to the air by convection and long-wave radiation, linearised with a combined
coefficient *h* = 25 W/m²K:

  *T*<sub>surface</sub> = *T*<sub>air</sub> + *k* × *a* × *G* / *h*

where *a* is the solar absorptance (asphalt 0.92, aged concrete 0.65, pavers 0.70, unpaved 0.75, wood
0.70), *k* reduces surfaces cooled by evaporation (grass 0.25, unpaved 0.8), and a shaded surface
receives only diffuse light, 15 % of *G*. *G* is the effective irradiance: the maximum of the current
global horizontal irradiance, 60 % of the value an hour earlier and 35 % of the value two hours
earlier, because pavement stores heat and remains hot after sunset. On a 109 °F afternoon the model
gives 172 °F for asphalt in sun and 154 °F for concrete, while shaded pavement and grass stay below
125 °F (51.7 °C), the threshold used for burns [3].

An edge's **hot share** is *x* × [*T*<sub>sun</sub> > 125 °F] + (1 − *x*) × [*T*<sub>shade</sub> > 125 °F].
Every walk reports the share of its length on pavement above 125 °F and the hottest surface on the
way. The **dog-safe** option multiplies each edge's cost by (1 + 4 × hot share), so a metre of hot
pavement costs five.

<p align="center">
  <img src="images/dog-off.jpg" alt="Memorial Union to the Biodesign Institute at 6 PM without the dog-safe option: 19 % of the balanced walk is on pavement over 125 °F" width="49%">
  <img src="images/dog-safe.jpg" alt="The same walk with the dog-safe option: 3 % on pavement over 125 °F" width="49%">
</p>

*Figure 7. Memorial Union → Biodesign Institute at 6 PM on 1 August 2026. Left: without the option,
19 % of the balanced walk is on pavement over 125 °F (the shortest, 52 %). Right: with **Dog-safe**,
3 %, for the same 0.3 mi; the panel notes that no cooler way avoids all hot pavement, since some
crossings are unavoidable.*

### 4.8 Walking after dark

After sunset shade no longer matters, so the cost function changes: a metre on a way tagged lit costs
1, on a way with unknown lighting 1.25, and on a way tagged unlit 3. The result reports the share on
lit and unlit ways.

![A walk at 9 PM in the dark theme that prefers lit streets: 97 % on lit streets](images/walk-night.jpg)

*Figure 8. At 9:00 PM (still 105 °F) the walk from the Memorial Union to East 5th Street runs 97 % on
lit streets.*

### 4.9 Water stops, step-free walks and the best time to leave

**Water stops.** Routing through each of *k* fountains would need 2*k* searches. Instead, two
multi-source Dijkstra searches with the walk's own cost function, one from the start and one from the
destination (the pedestrian graph is symmetric), give d(start, *s*) and d(*s*, end) for every fountain
*s*, and the planner picks the fountain minimising their sum. Two more searches build the legs.

![A walk from Coor Hall to the Biodesign Institute that stops at a bottle filler](images/water-stop.jpg)

*Figure 9. "Stop for water on the way" routes through the bottle filler that adds the least cost,
keeping 66 % of the walk in shade.*

**Step-free walks** treat stairs and ways tagged `wheelchair=no` as impassable, for both the preferred
and the comparison route, since step-free is a hard constraint.

**Best time to leave** plans the same walk at up to 16 departure times with each time's sun position
and sun strength, and ranks them by comfort, then shade, then earliness.

![Best time to leave from Coor Hall to the Biodesign Institute, from 3:00 PM: shade rises from 28 % to 54 % by 5:30 PM](images/best-time.jpg)

*Figure 10. From 3:00 PM the shaded share of the same walk rises from 28 % to 54 % at 5:30 PM as
shadows lengthen; the best departure is 5:45 PM.*

### 4.10 Driving: traffic, road weather and sun glare

A drive minimises the **conditioned travel time**, the free-flow time divided by a traffic factor and
a weather factor, each at most 1, so conditioned times are never shorter than free-flow times and the
A\* time heuristic stays admissible.

* **Traffic.** The HERE Traffic API returns, for the map's bounding box, every reported stretch of road
  with its polyline, current speed and free-flow speed. Segments are bucketed in a uniform grid, and
  each road edge takes the speed ratio of the nearest stretch within 15 m of its midpoint whose bearing
  is within 30°, so the two carriageways of a divided road get their own speeds. Live traffic applies
  within 15 minutes of now. Every HERE request is counted against a **monthly budget** kept in a file
  (4,000 requests by default, below the free plan's 5,000, and at most a day's share per day), so
  neither a restart nor a failing provider retried every two minutes can exceed the free allowance.
* **Road weather.** FHWA free-flow speed reductions [11] (midpoints of the published ranges): freeways
  −7.5 % in rain, −11.5 % in heavy rain, −34.5 % in snow; other roads −17.5 % when wet, −35 % in snow;
  −11 % in fog.
* **Sun glare.** An edge is *into the sun* when the sun is up, below 20° (35° for drivers whose sun
  visor does not shade their eyes) and within 25° of the driving direction. With glare avoidance on,
  such minutes cost three times as much, and the result states the glare avoided and its cost.

![Three drive choices from ASU to Tempe Marketplace; the selected route in blue, the alternatives in grey](images/screenshot-light.jpg)

*Figure 11. Drives offer two or three choices, labelled by what makes each different.*

![A south-west to north-east drive at 6:30 PM that avoids 1 minute of driving into the sun](images/drive-glare.jpg)

*Figure 12. At 6:30 PM on 1 August, with "Avoid driving into the sun", the route via South Rural Road
avoids the minute of low-sun glare on the fastest route's westbound legs.*

### 4.11 Route choices

For drives, the **penalty method** [7] runs a search, multiplies the cost of every edge on the route
found by 1.4, and searches again; a candidate is kept if its true cost is within 1.35× the best and it
shares at most 75 % of its length with the routes already kept (at most six extra searches). Each
alternative is labelled by what distinguishes it (*Shorter*, *Fewer turns*, *Least sun glare*) or by
its main road. For walks, the choices are the three shade preferences when their paths differ
(Figure 1).

### 4.12 Place search

The search box is backed by an **inverted index** over a sorted vocabulary of normalised tokens
(lower case, punctuation removed, abbreviations such as *st*, *ave* and *n* expanded). Each query word
matches the vocabulary range sharing its prefix by binary search; a word of four or more letters with
no match falls back to words within Levenshtein distance 1. Candidate sets are intersected and ranked
by match quality, a bonus when the first word matches the name's leading word, and an importance
score. Hidden keywords include alternative names, building codes (*MU*, *COOR*) and each place's
category, so *supermarket* or *cafe* finds places of that kind.

![Typing 'hayden' suggests Hayden Library and other places, buildings and streets](images/search.jpg)

*Figure 13. Search suggestions while typing, with each place's kind and nearest intersection.*

### 4.13 Directions and navigation

Consecutive edges with the same street name are merged into legs; a leg shorter than 35 m between two
legs of the same street is folded back, removing artefacts such as "turn onto Smith Rd for 14 m".
Bearing changes classify manoeuvres (continue < 20°, bear 20–60°, turn 60–135°, sharp 135–170°,
U-turn).

![The step-by-step directions of the walk from Coor Hall to the Biodesign Institute](images/walk-steps.jpg)

*Figure 14. Turn-by-turn steps of the walk in Figure 1.*

During **navigation** the application follows location fixes (ignoring those less accurate than
50 m), speaks the next instruction 150 m ahead and again at 30 m with the Web Speech API, advances
past steps within 15 m, announces arrival within 20 m, and requests a new route after two consecutive
fixes more than 40 m from the route.

<p align="center"><img src="images/navigation.jpg" alt="Navigation on a phone: Head east on a walkway, 9 min, Voice on and Stop" width="300"></p>

*Figure 15. Navigation on a phone, with the next instruction, the remaining time and voice control.*

### 4.14 Emergency features

Safety runs entirely on the device. The user may set a **danger phrase** of at least two words, an
emergency contact, and whether to call 911. While the application is open and listening is enabled,
speech recognition runs continuously; the transcript and phrase are normalised and matched as a
substring. Saying the phrase, or pressing the **SOS** button, opens a full-screen 10-second countdown
with a large *Cancel: I'm safe* button. The countdown doubles as time to obtain a fresh
high-accuracy location fix (a previous fix is used only if it is less than a minute old). When it
ends, Umbra opens the phone's Messages application with a text to the contact containing the time,
coordinates, accuracy and a map link, and offers a one-tap call to the contact or 911. Browsers do not
allow a page to send a text or place a call without a tap; the application states this limit. The
settings stay on the device; speech is recognised by the browser (Chrome sends audio to Google's
speech service, Safari to Apple's or recognises it on the device).

<p align="center">
  <img src="images/emergency-settings.jpg" alt="Emergency settings: danger phrase, emergency contact and Call 911" width="300">
  &nbsp;&nbsp;
  <img src="images/sos-countdown.jpg" alt="The SOS countdown: Alerting in 7 seconds unless you cancel" width="300">
</p>

*Figure 16. Left: emergency settings (example contact). Right: the countdown after pressing SOS.*

### 4.15 Offline routing with WebAssembly

Every read-only trip endpoint is implemented once, as a function from a path and query parameters to a
JSON response. The HTTP server calls it for each request; an `OfflineEngine` compiled with Emscripten
calls it from JavaScript in a Web Worker. The WebAssembly module is 507 KB (197 KB compressed). In
Settings, *Offline maps* downloads the module and the Tempe map files (21 MB) into a dedicated cache;
the engine loads them in about 1.5 s and then plans a drive in about 2 ms and a 3 km shaded walk in
about 130 ms in Chrome on a 2020 laptop. Compared side by side with the server, walks, drives and
search results were byte-identical apart from timings. Offline routes have no live weather, traffic or
pavement heat, and map images are not stored, as the OpenStreetMap tile policy forbids bulk downloads.

<p align="center">
  <img src="images/offline-maps.jpg" alt="Offline maps in Settings: Tempe, 21 MB on this device; Update, Remove and Always route on this device" width="300">
  &nbsp;&nbsp;
  <img src="images/mobile-settings.jpg" alt="Profile and settings on a phone" width="300">
</p>

*Figure 17. Left: offline maps after download. Right: Profile & settings.*

### 4.16 Ask Umbra: a tool-using assistant

Ask Umbra is a chat assistant built on a large language model served by Groq (`openai/gpt-oss-120b`).
The model never invents a route: it is given eleven **tools** that call the same engine as the HTTP
API (search places by name or kind, nearest first; plan a walk; plan a drive; get the weather with
pavement temperatures; find the best departure; find water; read a guide to the application; save a
place; change route options; open a screen; offer navigation) and answers from their results. The
server streams the reply to the browser as server-sent events, showing progress ("Planning a walk…")
and then the text as it is written; follow-up questions carry the earlier turns of the conversation.

Several design decisions address failure modes observed during development:

* **Privacy by name.** The model sees place *names* (`me`, `start`, `Home`), never coordinates; the
  server substitutes coordinates when a tool runs, so the user's location is not sent to the provider.
* **Units.** Asked to convert 2,350 m itself, the model answered "2.4 mi (≈ 2400 ft)". Tool results are
  therefore converted to US units on the server before the model sees them, and it quotes "1.5 mi".
* **Grounded application help.** Asked about the application without a guide, the model described
  features that do not exist. An `app_help` tool returns a guide checked against the user interface,
  and the model must answer application questions only from it.
* **Plain text and daylight.** Replies are rendered as plain text (Markdown markers are stripped), and
  street-lighting figures are removed from walk results while the sun is up, after the model was seen
  reporting a daytime walk as "lit".
* **Grounded places.** Places the model suggests must come from the search tool, not from its memory.
* **Termination.** The final round disallows tool calls, so a model that keeps searching still answers.

![Ask Umbra on desktop: asked for the shadiest dog-safe walk to Tempe Town Lake at 4 pm, it answers with distance, time, shade and pavement heat, and the route is drawn beside the chat](images/ask-umbra.jpg)

*Figure 18. Ask Umbra answers "Shadiest dog-safe walk from me to Tempe Town Lake at 4 pm?" by calling
the walk planner (1.6 mi, 30 min, 69 % in shade, no pavement over 125 °F); the route appears on the map
beside the chat.*

### 4.17 Accounts, security and privacy

Accounts are optional and store an email, an Argon2id password hash, saved places and the last 50
trips in SQLite; session tokens are random 32-byte values kept only as hashes. Users can export or
delete everything. The server applies token-bucket rate limits (20 requests/s per client, five sign-in
attempts, 20 assistant questions per hour per account), a strict Content-Security-Policy with no
inline script, same-site cookies plus a custom header against cross-site request forgery, and request
size and time limits. Map data and model output are inserted into the page as text, never as HTML.
Only the map's centre and bounding box are sent to weather and traffic providers, and logs omit query
strings. API keys are read only from the environment.

### 4.18 Deployment and operations

Umbra is deployed for a small group of users on a single **Oracle Cloud Always Free** virtual machine
(VM.Standard.E2.1.Micro: x86-64, 1 GB of memory, Ubuntu 24.04), at no cost. The capacity decision was
made by measurement: under eight concurrent shade-aware walk, drive and water-stop requests the server
peaked at about 120 MB resident memory, so the container is limited to 512 MB and a 2 GB swap file
guards the rest of the machine.

```mermaid
flowchart LR
    Dev[git push to main] --> CI[CI: builds, sanitizers,<br/>tests, Docker smoke test]
    CI -- passes --> Pub[publish.yml: build image,<br/>push to GHCR :latest and :commit]
    Pub --> GHCR[(GitHub Container<br/>Registry)]
    Timer[VM timer, every 5 min] -- pulls --> GHCR
    Timer --> App[Umbra container<br/>volume: accounts]
    Caddy[Caddy: HTTPS,<br/>automatic certificates] --> App
    Phone[Phones] --> Caddy
    Nightly[Nightly backup timer] --> App
```

*Figure 19. Continuous deployment. Every change reaches users only after the full test suite passes.*

* **Continuous deployment** is pull-based. When CI passes on `main`, a workflow builds the image and
  publishes it to GitHub Container Registry, tagged `latest` and with the commit hash. A systemd timer
  on the VM pulls `latest` every five minutes and restarts the container only when the image changed.
  GitHub therefore holds no SSH key or server address, and a rollback is a one-line pin to an earlier
  commit's tag.
* **HTTPS** is terminated by Caddy, which obtains and renews Let's Encrypt certificates; Umbra runs with
  HSTS, `Secure` cookies and client addresses taken from the proxy for rate limiting.
* **Persistence and backups.** Accounts live in a Docker volume that survives restarts and updates. A
  nightly timer takes an SQLite online backup (consistent while the server runs), verifies it with
  `PRAGMA integrity_check` and keeps 14 days.
* **Secrets** (Groq and HERE keys) exist only in a file readable by the administrator on the VM, never
  in the repository or the CI system; the HERE monthly budget on the server is set below the free
  allowance so that development use cannot push the account over it.
* **Access.** The live instance is private: the address is shared individually rather than published.

**Free-tier stack and capacity.** Every service in the deployment is used within a free tier, which
bounds how many people it can serve:

* *Compute:* the Oracle Always Free VM receives a fraction of one CPU. Measured on it, the server plans
  about 8 walks per second (each with all three shade choices; 105 ms median one at a time) and about
  20-25 drives per second, whatever the number of concurrent clients, using about 130 MB. Since a person
  plans a trip every half minute or so, a few dozen simultaneous users are served in well under a second.
* *Assistant:* Groq's free tier allows 100 model calls a day and 8,000 tokens a minute for the server. A
  question takes two to six calls (Section 4.16), so the assistant answers roughly 16-50 questions a day
  in total; this is the tightest limit.
* *Live data:* HERE allows 5,000 traffic requests a month (the server caps itself below that) and
  Open-Meteo is free for non-commercial use; both are fetched once per refresh for all users, so their
  cost does not grow with users.
* *Delivery:* GitHub Actions and GitHub Container Registry (free for public repositories), Caddy with
  Let's Encrypt certificates, a free `sslip.io` host name and the public OpenStreetMap tile servers,
  which allow light use only.

None of these limits is in the code. With a budget, a larger VM raises throughput roughly in proportion
to its cores (an 8-core laptop plans about 320 walks per second), paid Groq and HERE plans raise the
assistant and traffic quotas, a tile provider replaces the public tiles, and more instances behind a load
balancer scale further once accounts move from SQLite to a shared database such as PostgreSQL.

---

## 5. Evaluation

### 5.1 Experimental setup

**Trips.** 300 walking trips with origins and destinations drawn uniformly at random (fixed seed)
from a box covering the ASU Tempe campus and downtown Tempe (33.405–33.432 °N,
111.915–111.945 °W), with straight-line separations of 400–2,000 m. The shortest walks are 1,702 m on
average (median 1,697 m, range 516–3,836 m).

**Weather.** The archived Open-Meteo forecast for Tempe on **1 August 2026**, a clear summer day
(≈ 113 °F at 6 PM), replayed to the server so that every configuration sees identical, real weather.

**Hardware and software.** A 2020 laptop with an Intel Core i5-1038NG7 (4 cores, 8 threads), macOS,
Apple clang, Release build (`-O3`). Quality metrics come from the project's continuous integration.

**Reproduction.** `python3 tools/evaluate_walks.py` regenerates Tables 3–7 (Appendix A).

### 5.2 Shade by time of day

*Table 3. Mean share of the walk in shade, by departure time and preference (300 trips). Extra distance
is relative to the shortest walk; "changed" counts trips whose route differs from the shortest.*

| Time | Sun elevation | Sun strength | Comfort | Preference | Shade | Gain | Extra distance (mean / median) | Changed |
|---|---:|---:|---|---|---:|---:|---:|---:|
| 9:00 AM | 39.9° | 0.92 | caution | Shortest | 7.4 % | | | |
| | | | | Balanced | 19.7 % | +12.3 pts | 3.3 % / 1.8 % | 71 % |
| | | | | Most shade | 21.8 % | +14.4 pts | 5.2 % / 3.3 % | 78 % |
| 12:00 PM | 72.7° | 0.92 | dangerous | Shortest | 2.8 % | | | |
| | | | | Balanced | 10.3 % | +7.5 pts | 2.4 % / 0.5 % | 50 % |
| | | | | Most shade | 11.8 % | +9.0 pts | 3.6 % / 1.5 % | 60 % |
| 3:00 PM | 53.9° | 0.91 | dangerous | Shortest | 4.9 % | | | |
| | | | | Balanced | 16.2 % | +11.3 pts | 2.9 % / 1.4 % | 67 % |
| | | | | Most shade | 18.8 % | +13.9 pts | 5.2 % / 3.4 % | 75 % |
| **6:00 PM** | **16.7°** | **0.63** | dangerous | Shortest | 20.8 % | | | |
| | | | | **Balanced** | **36.1 %** | **+15.3 pts** | **3.1 % / 1.9 %** | 77 % |
| | | | | Most shade | 41.1 % | +20.3 pts | 8.1 % / 4.9 % | 89 % |

Three observations follow. First, **shade-aware routing helps at every hour**: the balanced preference
changes 50–77 % of the walks and roughly triples or quadruples the shaded share in the morning and
afternoon, for a median extra distance of under 2 %. Second, **attainable shade depends strongly on
the sun**: at noon, with the sun 73° high, shadows are short and even the shadiest walk is only 11.8 %
shaded; by 6 PM, with the sun 17° high, the shortest walk is already 20.8 % shaded and the balanced walk
36.1 %. Third, the **weather term matters**: at 6 PM the direct beam is 63 % of its clear-sky value, so
the planner accepts less detour per metre of shade than at midday, yet still gains the most shade.

### 5.3 Sun exposure and the cost of shade

*Table 4. Aggregate effect of the balanced preference over the 300 trips.*

| Time | Extra metres in shade | Extra metres walked | Shade per extra metre | Metres in direct sun |
|---|---:|---:|---:|---:|
| 3:00 PM | +67.2 km | +16.0 km | 4.2 m | −10.5 % |
| 6:00 PM | +90.7 km | +16.9 km | 5.4 m | −18.2 % |

Every extra metre walked buys four to five metres of shade, and at 6 PM the time spent in direct sun
falls by almost a fifth.

### 5.4 Pavement heat

*Table 5a. Share of the balanced walk on pavement over 125 °F, by time of day.*

| Time | 9:00 AM | 12:00 PM | 3:00 PM | 6:00 PM |
|---|---:|---:|---:|---:|
| On pavement over 125 °F | 80.3 % | 89.7 % | 83.8 % | 27.3 % |

*Table 5b. The dog-safe option at 6:00 PM.*

| Metric | Balanced | Balanced + dog-safe |
|---|---:|---:|
| Mean share on pavement over 125 °F | 27.3 % | 10.7 % |
| Metres on pavement over 125 °F (all trips) | | −59 % |
| Extra distance (mean / median) | | 4.5 % / 1.6 % |

The model predicts a median hottest surface of 173 °F at noon and 130 °F at 6 PM. During the day almost
any walk crosses burning pavement, which is the quantitative case for walking a dog in the evening; in
the evening the dog-safe option removes most of the remaining hot pavement for a small detour.

### 5.5 Lighting, water stops and glare

*Table 6. Other options.*

| Option | Result |
|---|---|
| Prefer lit streets (9:00 PM) | Share on lit ways 34.4 % → 62.9 %; on ways tagged unlit 1.4 % → 0.2 %; extra distance 1.9 % mean, 1.1 % median |
| Stop for water (6:00 PM) | Extra distance 358 m median, 544 m mean, with 15 mapped fountains |
| Avoid sun glare (400 random drives at 6:15 and 6:30 PM) | 308 drives face a low sun on the fastest route; avoidance cuts glare time by 8.8 % (mean 92 s → 84 s) and removes it entirely on 12 drives, for 2.4 % more driving time |

The glare result is a useful negative finding: on Tempe's east–west grid in August, a westbound
evening trip has few roads that are not within 25° of the setting sun, so glare can rarely be avoided
entirely; the option is most valuable where a diagonal or north–south alternative exists (Figure 12).

### 5.6 Computational performance

*Table 7. Drive search on the Tempe road network, 500 random origin–destination pairs (seed 42),
single thread.*

| Metric | Algorithm | Avg nodes settled | Avg time | Median | p95 |
|---|---|---:|---:|---:|---:|
| Fastest (time) | Dijkstra | 6,592 | 0.60 ms | 0.58 ms | 1.20 ms |
| Fastest (time) | A\* | 3,865 (−41 %) | 0.57 ms | 0.45 ms | 1.50 ms |
| Shortest (distance) | Dijkstra | 6,665 | 0.62 ms | 0.54 ms | 1.08 ms |
| Shortest (distance) | A\* | 1,922 (−71 %) | 0.30 ms | 0.19 ms | 0.88 ms |

Dijkstra and A\* returned identical optimal costs for all 500 queries; a repeat run gave averages
within 0.05 ms of these. A\* gains less for time
because its heuristic divides distance by the top speed to remain admissible.

*Table 8. Walk planning, one request at a time (first 100 evaluation trips, 6 PM).*

| Preference | Engine time, median | Engine time, p95 | HTTP round trip, median |
|---|---:|---:|---:|
| Shortest | 1.7 ms | 4.4 ms | 12.8 ms |
| Balanced (exact shadows for every relaxed edge) | 41.1 ms | 139.7 ms | 53.7 ms |

Shadow computation dominates the cost of a shade-aware walk; timings vary by about ±25 % between runs on
a laptop. Under load, one process serves about 2,150 drive routes, 320 shade-aware walks or 13,000
searches per second using about 40 MB of memory for the map (8 cores, 32 concurrent clients; see
[DEPLOYMENT.md](DEPLOYMENT.md#5-capacity)). Live weather and traffic are fetched once per refresh
interval for all users, so upstream usage does not grow with the number of users.

### 5.7 Correctness and software quality

* **Tests.** 191 GoogleTest cases and 17 JavaScript tests. Property tests compare the heap with a
  reference model over 20,000 random operations, Dijkstra with Bellman–Ford, A\* with Dijkstra, the
  multi-source search with the best of all pairs, and the spatial grid with brute force. Scenario tests
  cover traffic, rain, snow, fog, night, glare, hot pavement, water stops, departures, the offline
  engine, account security, and the assistant against a scripted model that streams its reply in
  7-byte pieces.
* **Continuous integration** on every change: Release builds with GCC, Debug builds with
  AddressSanitizer and UndefinedBehaviorSanitizer with both GCC and Clang, all with compiler
  warnings treated as errors (a macOS build runs weekly); the WebAssembly build; a Docker image smoke test; the drive
  benchmark (which fails if Dijkstra and A\* ever disagree); and CodeQL static analysis. Only a
  green run on `main` publishes a deployable image (Section 4.18).
* **Size.** 8,667 lines of C++ in the engine and server, 3,028 lines of C++ tests, 3,376 lines of
  JavaScript and 887 lines of CSS, with no graph, geometry or routing libraries.

### 5.8 Assistant behaviour

The assistant was evaluated qualitatively against the real Groq service and quantitatively against a
scripted model in the test suite. The scripted tests check that tool results reach the model in US
units, that place searches by kind return the nearest results first, that application questions are
answered through `app_help`, that lighting figures are present for an evening walk and absent at noon,
and that the final round forbids tool calls. Manually, with the measures of Section 4.16, it handled
each category of question:

| Question type | Example | Behaviour |
|---|---|---|
| Trip | "Shadiest dog-safe walk from me to Tempe Town Lake at 4 pm?" | Calls the walk planner; quotes distance, time, shade and hot pavement (Figure 18) |
| Nearby place | "Closest grocery store?" | Searches supermarkets, nearest first |
| Application | "How do offline maps work?" | Calls `app_help` and answers from the guide |
| General | "Explain binary search" | Answers from general knowledge |

On Groq's free plan, the per-minute token limit allowed only a few questions in quick succession; the
server reports the provider's retry interval to the user.

### 5.9 Summary of metrics

| Metric | Value |
|---|---|
| Shade gained at 6 PM (balanced vs shortest) | 20.8 % → 36.1 % of the walk, median +1.9 % distance |
| Reduction of metres in direct sun at 6 PM | −18.2 % |
| Shade per extra metre walked | 4.2 m (3 PM) to 5.4 m (6 PM) |
| Reduction of metres on pavement over 125 °F (dog-safe, 6 PM) | −59 % |
| Lit share of night walks (prefer lit) | 34.4 % → 62.9 % |
| Drive search, A\* | 0.57 ms mean (fastest), 0.30 ms (shortest) |
| Nodes explored by A\* vs Dijkstra | −41 % (time), −71 % (distance) |
| Shade-aware walk, engine time | 41 ms median |
| Throughput, one process | ≈ 2,150 drives/s, 320 walks/s, 13,000 searches/s |
| Offline engine | 507 KB WebAssembly (197 KB compressed); 21 MB map download |
| Tests | 191 C++ + 17 JavaScript, under sanitizers, in CI |

---

## 6. User guide

### 6.1 Installation

**Requirements:** macOS or Linux, a C++20 compiler (Clang ≥ 14 or GCC ≥ 11), CMake ≥ 3.25, Ninja,
libsodium, SQLite and libcurl.

```bash
brew install cmake ninja libsodium                       # macOS
sudo apt install g++ cmake ninja-build pkg-config \
  libcurl4-openssl-dev libsqlite3-dev libsodium-dev       # Debian / Ubuntu

cmake --preset release && cmake --build --preset release && ctest --preset release
./build/release/umbra_server                             # open http://127.0.0.1:8080
```

Two optional features need keys in a `.env` file (never committed): `HERE_API_KEY` for live traffic
and `GROQ_API_KEY` for Ask Umbra; without them those features are hidden. `scripts/build_wasm.sh`
builds the offline engine. For another city, `scripts/fetch_all.sh` downloads the same data for any
bounding box.

**On a phone.** Open the HTTPS address of a running instance and choose **Add to Home Screen** in
Safari (iPhone) or **Install app** in Chrome (Android); Umbra then opens full-screen with its own icon.
The author's hosted instance is private: contact the author for the link. To host your own, follow
[DEPLOYMENT.md](DEPLOYMENT.md), which covers a free Oracle Cloud VM, any Docker platform, and an HTTPS
tunnel to a laptop for quick tests.

### 6.2 Planning a walk

1. **Allow location** when the browser asks; your position appears as a blue dot.
2. **Search** for a destination by name (*Hayden Library*), building code (*COOR*), street,
   intersection (*Mill & University*) or kind of place (*cafe*), or tap the map, then **Directions**.
   *Start here* makes a place the starting point; *Save* adds it to your places when signed in.
3. Choose **Walk**. The panel shows the weather and its comfort rating, then up to three choices
   (*Balanced shade*, *Shortest*, *Most shade*) with time, distance, share in shade and share on hot
   pavement. Tap a choice, or a grey line on the map.
4. Tap the departure time (*Leave now*) to plan for later: shadows and weather follow the chosen time.
5. **Steps** lists the turns; **Best time** compares departures; **Start** begins navigation.

<p align="center">
  <img src="images/mobile.jpg" alt="Phone: the Coor Hall to Biodesign walk at 6 PM with three shade choices" width="300">
  &nbsp;&nbsp;
  <img src="images/mobile-settings.jpg" alt="Phone: Profile and settings" width="300">
</p>

*Figure 20. On a phone the route choices appear in a bottom sheet that can be dragged to three heights.*

### 6.3 Route options

Open the options button beside the departure time:

| Option | Mode | Effect |
|---|---|---|
| Leaving at | both | Departure time for shadows, weather and glare |
| Prefer Fastest / Shortest | drive | Optimise time or distance |
| Avoid driving into the sun | drive | Steer away from roads heading into a low sun |
| My sun visor doesn't shade my eyes | drive | Count glare up to a higher sun (35°) |
| Shade: Shortest / Balanced / Most shade | walk | How much detour a metre of shade is worth |
| Step-free (avoid stairs) | walk | Never use stairs |
| Stop for water on the way | walk | Route via the best drinking fountain |
| Dog-safe (avoid hot pavement) | walk | Avoid pavement over 125 °F (needs live weather) |
| Show building shadows | walk | Draw shadows for the departure time |

### 6.4 Navigation

Tap **Start**. The banner shows the next instruction and the panel the remaining time; instructions
are spoken (*Voice on* toggles speech). If you leave the route, Umbra plans a new one from where you
are. **Stop** ends navigation.

### 6.5 Emergency setup and SOS

1. Open **Profile & settings → Emergency**.
2. Enter a **danger phrase** of two or more words, an **emergency contact** name and number, and
   choose whether to **call 911**.
3. Optionally turn on **Listen for my danger phrase**; Umbra listens only while it is open on screen.
4. In an emergency, say the phrase or press the red **SOS** button. A 10-second countdown starts;
   press **Cancel: I'm safe** to stop it. Otherwise your Messages app opens with a text to your contact
   containing your current location: press **Send**. A **Call** button follows.

This is a convenience, not a replacement for calling 911 yourself.

### 6.6 Offline maps

Open **Profile & settings → Offline maps → Download** (21 MB, once). Afterwards routes are planned on
your device whenever there is no connection, or always if you turn on **Always route on this device**.
Offline there is no live weather, traffic, pavement heat, accounts or Ask Umbra, and the map background
may be blank where images were not cached.

### 6.7 Ask Umbra

Press the round sparkle button at the bottom right (or **Help & Ask Umbra** in settings). On a
computer the chat opens in the top-right corner, beside the route. Ask, for example:

* *"Shadiest walk from Coor Hall to the MU after 4 pm?"*
* *"Is it too hot for my dog right now?"* · *"Where's the nearest water?"*
* *"Closest grocery store?"* · *"Save this as Home"*
* *"How do offline maps work?"* · *"What is the danger phrase?"*

Answers stream as they are written; routes appear on the map; follow-up questions remember the
conversation until **New chat**. The assistant can change route options, open a screen, save a place
and offer navigation. It requires an account and is limited to 20 questions an hour.

### 6.8 Accounts, appearance and developer mode

* **Account:** create one to keep saved places and recent trips; *Download my data* exports everything,
  *Delete account* removes it.
* **Appearance:** System, Light or Dark.
* **Developer mode:** reveals the algorithm choice (Dijkstra or A\*), an animation of the search, and
  the number of nodes explored and the computation time.

### 6.9 Driving

Choose **Drive**. Times include live traffic (with a HERE key, within 15 minutes of now) and slowdowns
for rain, fog and snow; *Traffic adds N min* appears when there is a delay, and *Times assume normal
traffic* when live traffic is unavailable or the monthly request limit has been reached.

---

## 7. Limitations and threats to validity

* **Map completeness.** Shade accuracy depends on OpenStreetMap: fewer than 3 % of Tempe's buildings
  have a mapped height, so heights are estimated; courtyards in multipolygons count as solid and awnings
  are not modelled. Only 16 of 194 ASU buildings have mapped entrances, lighting is tagged on about 11 %
  of walkways and 15 fountains are mapped.
* **Pavement temperature is modelled, not measured.** The energy balance ignores wind, material age and
  colour beyond broad classes; it is designed to separate "burns" from "safe", not to predict a
  thermometer reading. It has not been validated against field measurements.
* **Weather** is one forecast point for the whole map. The evaluation uses a single clear summer day;
  results on cloudy days, in other seasons or other cities will differ (by design, cloud cover reduces
  shade-seeking).
* **Evaluation trips** are uniformly random within a box rather than drawn from observed pedestrian
  demand, and the evaluation measures the route, not human thermal comfort or behaviour.
* **Traffic** is live only; there are no historical speed profiles, and turn restrictions are not
  modelled. Glare ignores buildings, trees and terrain that may block a low sun.
* **Browser limits.** A web page cannot send a text or place a call without a tap, and speech
  recognition only runs while the page is open.
* **Assistant.** General-knowledge answers come from the language model and can be wrong; the free
  plan limits throughput.
* **Scale.** Plain Dijkstra/A\* suits a city; a state or country would need preprocessing such as
  Contraction Hierarchies or landmarks.
* **Operations.** The hosted instance is a single small VM: no redundancy, backups kept on the same
  machine, and an address tied to its public IP. It runs on free tiers whose quotas (Section 4.18), above
  all the assistant's 100 model calls a day, suit a handful of users rather than a public launch.

---

## 8. Future work

1. **Validation:** compare the shadow and pavement models with field measurements (mean radiant
   temperature, surface thermometers) along routes on campus.
2. **Better inputs:** building heights from LiDAR, tree canopy from imagery, and mapped entrances,
   lighting and fountains contributed back to OpenStreetMap.
3. **Thermal cost:** replace the binary sun/shade exposure with an estimate of mean radiant temperature
   or a heat-stress index along the route.
4. **Historical traffic** profiles for planning future drives, and turn restrictions with an
   edge-based graph.
5. **Scale:** time-dependent extensions of Contraction Hierarchies to support larger regions.
6. **User study** of route acceptance and perceived comfort.

---

## 9. Conclusion

Umbra shows that shade, heat and light can be treated as first-class routing quantities at interactive
speed. Exact shadows for the departure time, scaled by forecast sunlight, raise the shaded share of an
evening walk across ASU from about a fifth to more than a third for a median detour of under 2 %; a
pavement-temperature model cuts the distance a dog walks on burning pavement by more than half; and
the same C++ engine runs on a server and on a phone without a connection. The evaluation also shows
the limits of routing alone: at midday in a Tempe summer almost every walk crosses burning pavement
and little shade exists, so *when* to walk matters as much as *where*, which is why Umbra recommends a
departure time as well as a route.

---

## 10. References

1. Maricopa County Department of Public Health. *Heat Deaths Report, 2023.* Phoenix, AZ, 2024.
2. Middel, A., AlKhaled, S., Schneider, F. A., Hagen, B., Coseo, P. "50 Grades of Shade."
   *Bulletin of the American Meteorological Society* 102 (9), 2021.
3. Moritz, A. R., Henriques, F. C. "Studies of Thermal Injury II: The Relative Importance of Time and
   Surface Temperature in the Causation of Cutaneous Burns." *American Journal of Pathology* 23 (5),
   1947.
4. Dijkstra, E. W. "A Note on Two Problems in Connexion with Graphs." *Numerische Mathematik* 1, 1959.
5. Hart, P. E., Nilsson, N. J., Raphael, B. "A Formal Basis for the Heuristic Determination of Minimum
   Cost Paths." *IEEE Transactions on Systems Science and Cybernetics* 4 (2), 1968.
6. Geisberger, R., Sanders, P., Schultes, D., Delling, D. "Contraction Hierarchies: Faster and Simpler
   Hierarchical Routing in Road Networks." *WEA*, 2008.
7. Bader, R., Dees, J., Geisberger, R., Sanders, P. "Alternative Route Graphs in Road Networks."
   *TAPAS*, 2011.
8. NOAA Global Monitoring Laboratory. *NOAA Solar Calculator* (equations after Meeus, J.,
   *Astronomical Algorithms*, 1991).
9. Meinel, A. B., Meinel, M. P. *Applied Solar Energy: An Introduction.* Addison-Wesley, 1976.
10. Amanatides, J., Woo, A. "A Fast Voxel Traversal Algorithm for Ray Tracing." *Eurographics*, 1987.
11. US Federal Highway Administration. *Road Weather Management Program: How Do Weather Events Impact
    Roads?*
12. US National Weather Service. *Heat Index* and its categories of caution.
13. OpenStreetMap contributors. Map data under the Open Database License (ODbL).
14. Open-Meteo. Weather Forecast and Historical Forecast APIs, CC BY 4.0.
15. Sharir, M. "A Strong-Connectivity Algorithm and its Applications in Data Flow Analysis."
    *Computers & Mathematics with Applications* 7 (1), 1981 (Kosaraju's algorithm).

---

## Appendix A: Reproducing the results

```bash
cmake --preset release && cmake --build --preset release
./build/release/umbra_bench data/tempe.osm.json 500     # Table 7: Dijkstra vs A*
python3 tools/evaluate_walks.py                          # Tables 3-6 and 8 (about 2 minutes)
ctest --preset release                                   # the test suite
cmake --preset debug && cmake --build --preset debug && ctest --preset debug   # under sanitizers
```

`tools/evaluate_walks.py` downloads the archived Open-Meteo forecast for the evaluation day (only the
map's centre is sent), starts `umbra_server` with that forecast replayed, accounts off and live traffic
off, plans the trips described in Section 5.1 with a fixed random seed, and prints the tables.
`--day`, `--walks` and `--drives` change the experiment. The figures were captured from the same
server in a headless browser at 1440 × 900 (desktop) and 393 × 852 at 2× (phone), with the location
set to the Memorial Union and an example account.

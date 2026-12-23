#!/usr/bin/env python3
"""Reproduce the evaluation in docs/REPORT.md (section 5).

Downloads the archived Open-Meteo forecast for Tempe on the evaluation day, replays it to a local
umbra_server (so every run sees the same, real weather), plans the same random trips with each
option and prints the tables of the report.

    cmake --preset release && cmake --build --preset release
    python3 tools/evaluate_walks.py                # about 3 minutes; needs an internet connection once

Only the map's centre is sent to Open-Meteo. No API keys are used: live traffic is off, so drive
times are free-flow, as in the report.
"""

import argparse
import datetime as dt
import http.server
import json
import math
import random
import statistics as st
import subprocess
import tempfile
import threading
import time
import urllib.request
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
CENTRE = (33.4200, -111.9300)
WALK_BOX = (33.405, 33.432, -111.945, -111.915)  # ASU Tempe campus and downtown Tempe
DRIVE_BOX = (33.39, 33.44, -111.96, -111.90)
MST = dt.timezone(dt.timedelta(hours=-7))  # Arizona does not observe daylight saving time
HOURLY = ("temperature_2m,apparent_temperature,cloud_cover,precipitation,weather_code,wind_speed_10m,"
          "uv_index,direct_normal_irradiance,shortwave_radiation")


def archived_forecast(day: dt.date) -> bytes:
    """The Open-Meteo historical forecast around `day`, in the format the server parses."""
    url = ("https://historical-forecast-api.open-meteo.com/v1/forecast"
           f"?latitude={CENTRE[0]}&longitude={CENTRE[1]}&hourly={HOURLY}&timeformat=unixtime&timezone=GMT"
           f"&start_date={day - dt.timedelta(days=1)}&end_date={day + dt.timedelta(days=1)}")
    # curl rather than urllib: python.org builds on macOS ship without root certificates.
    return subprocess.run(["curl", "-fsS", "--max-time", "60", url], check=True, capture_output=True).stdout


def replay(body: bytes, port: int) -> None:
    """Serve `body` for any GET, standing in for the live forecast."""
    class Handler(http.server.BaseHTTPRequestHandler):
        def do_GET(self):
            self.send_response(200)
            self.send_header("Content-Type", "application/json")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)

        def log_message(self, *args):
            pass

    server = http.server.ThreadingHTTPServer(("127.0.0.1", port), Handler)
    threading.Thread(target=server.serve_forever, daemon=True).start()


def haversine_m(a, b):
    p1, p2 = math.radians(a[0]), math.radians(b[0])
    dp, dl = p2 - p1, math.radians(b[1] - a[1])
    return 2 * 6371000 * math.asin(math.sqrt(math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2))


def random_pairs(rng, box, count, min_m, max_m):
    pairs = []
    while len(pairs) < count:
        a = (rng.uniform(box[0], box[1]), rng.uniform(box[2], box[3]))
        b = (rng.uniform(box[0], box[1]), rng.uniform(box[2], box[3]))
        if min_m <= haversine_m(a, b) <= max_m:
            pairs.append((a, b))
    return pairs


def get(base, path, a, b, **query):
    q = "&".join(f"{k}={v}" for k, v in query.items())
    url = f"{base}{path}?from={a[0]:.6f},{a[1]:.6f}&to={b[0]:.6f},{b[1]:.6f}&{q}"
    with urllib.request.urlopen(url, timeout=60) as response:
        return json.load(response)


def percentile(values, p):
    values = sorted(values)
    return values[min(len(values) - 1, int(p / 100 * len(values)))]


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--day", default="2026-08-01", help="evaluation day (local, MST) [2026-08-01]")
    parser.add_argument("--walks", type=int, default=300, help="random walking trips [300]")
    parser.add_argument("--drives", type=int, default=200, help="random drives per departure time [200]")
    parser.add_argument("--server", default=str(ROOT / "build/release/umbra_server"))
    parser.add_argument("--port", type=int, default=8191)
    args = parser.parse_args()

    day = dt.date.fromisoformat(args.day)
    at = lambda hour, minute=0: int(dt.datetime(day.year, day.month, day.day, hour, minute, tzinfo=MST).timestamp())
    replay(archived_forecast(day), args.port + 1)
    base = f"http://127.0.0.1:{args.port}"
    with tempfile.TemporaryDirectory() as tmp:
        server = subprocess.Popen(
            [args.server, "--port", str(args.port), "--db", "off", "--rate-limit", "0", "--traffic-limit", "0",
             "--weather-url", f"http://127.0.0.1:{args.port + 1}/v1/forecast"],
            cwd=tmp, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            for _ in range(120):
                try:
                    urllib.request.urlopen(base + "/api/info", timeout=2)
                    break
                except OSError:
                    time.sleep(0.5)
            time.sleep(2)  # first weather fetch
            run(base, at, args)
        finally:
            server.terminate()


def run(base, at, args):
    rng = random.Random(20260801)
    walks = random_pairs(rng, WALK_BOX, args.walks, 400, 2000)

    def plan_all(**query):
        with ThreadPoolExecutor(8) as pool:
            responses = list(pool.map(lambda p: get(base, "/api/walk", p[0], p[1], **query), walks))
        return [r["preferred"]["summary"] for r in responses], responses[0]

    lengths, _ = plan_all(time=at(18), shade="shortest")
    print(f"Trips: {len(walks)} random walks in the ASU / downtown box, {st.mean(s['distanceM'] for s in lengths):.0f} m "
          f"mean shortest length (median {st.median(s['distanceM'] for s in lengths):.0f} m, "
          f"{min(s['distanceM'] for s in lengths):.0f}-{max(s['distanceM'] for s in lengths):.0f} m)\n")

    # Table 3: shade by time of day and preference.
    print("Table 3. Shade by departure time and preference (mean over trips)")
    print("time   sun elev  strength  comfort    | pref      shade %  gain (pts)  extra distance mean / median  trips changed")
    by_time = {}
    for hour in (9, 12, 15, 18):
        runs = {pref: plan_all(time=at(hour), shade=pref) for pref in ("shortest", "balanced", "max")}
        by_time[hour] = runs
        shortest = runs["shortest"][0]
        sample = runs["shortest"][1]
        head = (f"{hour:02d}:00  {sample['sun']['elevationDeg']:5.1f}°   {sample['sunStrength']:.2f}      "
                f"{sample['weather']['comfort']['level']:<10}")
        for pref in ("shortest", "balanced", "max"):
            s = runs[pref][0]
            extra = [(x["distanceM"] / y["distanceM"] - 1) * 100 for x, y in zip(s, shortest)]
            gain = st.mean(x["shadePct"] - y["shadePct"] for x, y in zip(s, shortest))
            changed = sum(1 for e in extra if abs(e) > 0.5) / len(s) * 100
            print(f"{head if pref == 'shortest' else ' ' * len(head)} | {pref:<9} {st.mean(x['shadePct'] for x in s):6.1f}  "
                  f"{gain:+8.1f}    {st.mean(extra):5.1f} % / {st.median(extra):4.1f} %             {changed:4.0f} %")

    # Table 4: metres of sun avoided per extra metre walked.
    print("\nTable 4. Sun exposure, balanced vs shortest")
    for hour in (15, 18):
        s, b = by_time[hour]["shortest"][0], by_time[hour]["balanced"][0]
        extra = sum(x["distanceM"] - y["distanceM"] for x, y in zip(b, s))
        gained = sum(x["shadedM"] - y["shadedM"] for x, y in zip(b, s))
        sun_s = sum(y["distanceM"] - y["shadedM"] for y in s)
        sun_b = sum(x["distanceM"] - x["shadedM"] for x in b)
        print(f"{hour:02d}:00  +{gained / 1000:.1f} km in shade for +{extra / 1000:.1f} km walked "
              f"({gained / extra:.1f} m of shade per extra metre); metres in sun {(sun_b / sun_s - 1) * 100:+.1f} %")

    # Tables 5-6: hot pavement, lighting and water.
    balanced = by_time[18]["balanced"][0]
    dog, _ = plan_all(time=at(18), shade="balanced", coolSurfaces="true")
    hot = lambda runs: sum(x["hotPct"] * x["distanceM"] / 100 for x in runs)
    print("\nTables 5-6. Pavement heat and other walking options (18:00 unless noted)")
    print(f"Dog-safe: share on pavement over 125 °F {st.mean(x['hotPct'] for x in balanced):.1f} % -> "
          f"{st.mean(x['hotPct'] for x in dog):.1f} % (metres on hot pavement {(hot(dog) / hot(balanced) - 1) * 100:+.0f} %); "
          f"extra distance {st.mean((x['distanceM'] / y['distanceM'] - 1) * 100 for x, y in zip(dog, balanced)):.1f} % mean, "
          f"{st.median((x['distanceM'] / y['distanceM'] - 1) * 100 for x, y in zip(dog, balanced)):.1f} % median; "
          f"hottest surface median {st.median(x['maxSurfaceC'] for x in balanced) * 9 / 5 + 32:.0f} °F "
          f"(noon {st.median(x['maxSurfaceC'] for x in by_time[12]['balanced'][0]) * 9 / 5 + 32:.0f} °F)")
    for hour in (9, 12, 15, 18):
        print(f"  share on hot pavement at {hour:02d}:00, balanced: {st.mean(x['hotPct'] for x in by_time[hour]['balanced'][0]):.1f} %")
    unlit, _ = plan_all(time=at(21), shade="balanced", preferLit="false")
    lit, _ = plan_all(time=at(21), shade="balanced", preferLit="true")
    print(f"After dark (21:00): on lit ways {st.mean(x['litPct'] for x in unlit):.1f} % -> {st.mean(x['litPct'] for x in lit):.1f} %, "
          f"on ways tagged unlit {st.mean(x['unlitPct'] for x in unlit):.1f} % -> {st.mean(x['unlitPct'] for x in lit):.1f} %; extra distance "
          f"{st.mean((x['distanceM'] / y['distanceM'] - 1) * 100 for x, y in zip(lit, unlit)):.1f} % mean, "
          f"{st.median((x['distanceM'] / y['distanceM'] - 1) * 100 for x, y in zip(lit, unlit)):.1f} % median")
    water, _ = plan_all(time=at(18), shade="balanced", viaWater="true")
    print(f"Water stop: extra distance {st.median(x['distanceM'] - y['distanceM'] for x, y in zip(water, balanced)):.0f} m median, "
          f"{st.mean(x['distanceM'] - y['distanceM'] for x, y in zip(water, balanced)):.0f} m mean")

    # Table 6, continued: glare.
    drives = []
    for minute in (15, 30):
        drives += [(a, b, at(18, minute)) for a, b in random_pairs(rng, DRIVE_BOX, args.drives, 1000, 8000)]
    with ThreadPoolExecutor(8) as pool:
        routes = list(pool.map(lambda d: get(base, "/api/route", d[0], d[1], time=d[2], avoidGlare="true"), drives))
    glare = [(r["conditions"]["glareAvoided"], r["conditions"]["glareS"], r["summary"]["durationS"]) for r in routes]
    glare = [g for g in glare if g[0]["fastestGlareS"] > 0]
    before = sum(g[0]["fastestGlareS"] for g in glare)
    after = sum(g[1] for g in glare)
    slower = sum(g[2] for g in glare) / sum(g[0]["fastestDurationS"] for g in glare) - 1
    print(f"\nTable 6 (glare). Sun glare, 18:15 and 18:30: {len(glare)} of {len(routes)} drives face a low sun on the fastest route; "
          f"avoiding it cuts glare time {(after / before - 1) * 100:+.1f} % (mean {before / len(glare):.0f} s -> "
          f"{after / len(glare):.0f} s), removes it on {sum(1 for g in glare if g[1] == 0)} drives, for {slower * 100:+.1f} % driving time")

    # Table 8: latency, one request at a time (Table 7 is umbra_bench).
    print("\nTable 8. Engine time per walk, one request at a time (first 100 trips)")
    for pref in ("shortest", "balanced"):
        ms, wall = [], []
        for a, b in walks[:100]:
            t0 = time.perf_counter()
            ms.append(get(base, "/api/walk", a, b, time=at(18), shade=pref)["preferred"]["summary"]["computeMs"])
            wall.append((time.perf_counter() - t0) * 1000)
        print(f"{pref:<9} engine median {percentile(ms, 50):.1f} ms, p95 {percentile(ms, 95):.1f} ms; "
              f"HTTP round trip median {percentile(wall, 50):.1f} ms, p95 {percentile(wall, 95):.1f} ms")


if __name__ == "__main__":
    main()

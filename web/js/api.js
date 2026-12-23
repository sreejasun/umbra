// Thin client for the C++ server's JSON API (see docs/API.md). With offline
// maps downloaded, trip requests fall back to the same engine on this device.

import { deviceFirst, offlineRecord, requestOnDevice } from "./offline.js";
import { SseParser } from "./sse.js";

/** Endpoints the offline engine answers (server::kTripEndpoints). */
const DEVICE_PATHS = new Set([
  "/api/info",
  "/api/nearest",
  "/api/search",
  "/api/route",
  "/api/walk",
  "/api/walk/departures",
  "/api/weather",
  "/api/sun",
  "/api/shadows",
]);

class ApiError extends Error {
  constructor(message) {
    super(message);
    this.name = "ApiError";
  }
}

/**
 * One request. State-changing calls send JSON with the X-Umbra-Request header,
 * which the server requires as cross-site request forgery protection.
 */
async function request(method, path, { params = {}, body } = {}) {
  const local = method === "GET" && DEVICE_PATHS.has(path) && offlineRecord() !== null;
  if (local && deviceFirst()) return onDevice(path, params);
  const query = new URLSearchParams(params).toString();
  const url = query ? `${path}?${query}` : path;
  const headers = { Accept: "application/json" };
  if (method !== "GET") {
    headers["Content-Type"] = "application/json";
    headers["X-Umbra-Request"] = "1";
  }

  let response;
  try {
    response = await fetch(url, {
      method,
      headers,
      credentials: "same-origin",
      body: body === undefined ? undefined : JSON.stringify(body),
    });
  } catch {
    if (local) return onDevice(path, params); // no connection: route with the offline maps
    throw new ApiError("Could not reach the routing server. Check your connection.");
  }

  let data;
  try {
    data = await response.json();
  } catch {
    throw new ApiError(`Unexpected response from server (HTTP ${response.status})`);
  }
  if (!response.ok) throw new ApiError(data.error || `Request failed (HTTP ${response.status})`);
  return data;
}

async function onDevice(path, params) {
  try {
    return await requestOnDevice(path, params);
  } catch (err) {
    throw new ApiError(err.message);
  }
}

const getJson = (path, params) => request("GET", path, { params });

const point = (p) => `${p.lat.toFixed(6)},${p.lng.toFixed(6)}`;
/** One point, or several alternatives (a building's entrances) joined by ";". */
const points = (p) => (Array.isArray(p) ? p.map(point).join(";") : point(p));
const flag = (value) => (value ? "true" : "false");

/** Shared trip parameters: ends, optional names. */
function tripParams(from, to, { fromName, toName }) {
  const params = { from: points(from), to: points(to) };
  if (fromName) params.fromName = fromName;
  if (toName) params.toName = toName;
  return params;
}

function walkParams(from, to, o) {
  return {
    ...tripParams(from, to, o),
    time: o.time,
    shade: o.shade,
    algorithm: o.algorithm ?? "dijkstra",
    explored: flag(o.explored),
    avoidStairs: flag(o.avoidStairs),
    viaWater: flag(o.viaWater),
    coolSurfaces: flag(o.coolSurfaces),
    alternatives: flag(o.alternatives),
  };
}

export const api = {
  info: () => getJson("/api/info"),
  search: (query, limit = 8) => getJson("/api/search", { q: query, limit }),
  nearest: (p) => getJson("/api/nearest", { lat: p.lat.toFixed(6), lng: p.lng.toFixed(6) }),
  sun: (time) => getJson("/api/sun", { time }),
  weather: (time) => getJson("/api/weather", { time }),
  shadows: (bounds, time) => getJson("/api/shadows", { bbox: bounds.join(","), time }),

  walk: (from, to, options) => getJson("/api/walk", walkParams(from, to, options)),

  departures: (from, to, options, { step = 900, count = 12 } = {}) =>
    getJson("/api/walk/departures", { ...walkParams(from, to, { ...options, explored: false }), step, count }),

  route: (from, to, options) =>
    getJson("/api/route", {
      ...tripParams(from, to, options),
      metric: options.metric,
      algorithm: options.algorithm,
      explored: flag(options.explored),
      time: options.time,
      avoidGlare: flag(options.avoidGlare),
      glareMaxElevation: options.glareMaxElevation ?? 20,
      alternatives: flag(options.alternatives),
    }),

  // Accounts
  me: () => getJson("/api/me"),
  register: (email, password, name) => request("POST", "/api/auth/register", { body: { email, password, name } }),
  login: (email, password) => request("POST", "/api/auth/login", { body: { email, password } }),
  logout: () => request("POST", "/api/auth/logout", { body: {} }),
  deleteAccount: () => request("DELETE", "/api/me"),
  places: () => getJson("/api/me/places"),
  addPlace: (name, p) => request("POST", "/api/me/places", { body: { name, position: [p.lat, p.lng] } }),
  deletePlace: (id) => request("DELETE", `/api/me/places/${encodeURIComponent(id)}`),
  trips: () => getJson("/api/me/trips"),
  addTrip: (trip) => request("POST", "/api/me/trips", { body: trip }),
  clearTrips: () => request("DELETE", "/api/me/trips"),

  ask,
};

/**
 * Ask the trip assistant. The answer streams back as server-sent events:
 * `onTool(name)` when a tool starts, `onText(piece)` as the answer is written.
 * Resolves with {answer, route, actions, toolsUsed}.
 */
async function ask(body, { onText = () => {}, onTool = () => {} } = {}) {
  let response;
  try {
    response = await fetch("/api/assistant", {
      method: "POST",
      headers: {
        Accept: "text/event-stream",
        "Content-Type": "application/json",
        "X-Umbra-Request": "1",
      },
      credentials: "same-origin",
      body: JSON.stringify(body),
    });
  } catch {
    throw new ApiError("Could not reach the server. Check your connection.");
  }
  if (!response.ok) {
    const data = await response.json().catch(() => ({}));
    throw new ApiError(data.error || `Request failed (HTTP ${response.status})`);
  }
  const parser = new SseParser();
  const reader = response.body.pipeThrough(new TextDecoderStream()).getReader();
  for (;;) {
    const { value, done } = await reader.read();
    if (done) break;
    for (const { event, data } of parser.feed(value)) {
      const payload = JSON.parse(data);
      if (event === "text") onText(payload.text);
      else if (event === "tool") onTool(payload.name);
      else if (event === "error") throw new ApiError(payload.error);
      else if (event === "done") return payload;
    }
  }
  throw new ApiError("The answer was cut off. Try again.");
}

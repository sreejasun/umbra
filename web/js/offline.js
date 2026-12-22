// Offline maps: download the map files and the routing engine (the server's C++
// compiled to WebAssembly), then plan routes on this device with no connection.
// Weather, traffic, accounts and the assistant need the server; map tiles are
// not stored (the OpenStreetMap tile policy forbids bulk downloads).

const CACHE = "umbra-offline";
const KEY = "umbra.offline";
const ENGINE_FILES = ["/offline/umbra-engine.mjs", "/offline/umbra-engine.wasm"];

/** What was downloaded: {files, bytes, region, timezone, savedAt, alwaysOnDevice}, or null. */
export function offlineRecord() {
  try {
    return JSON.parse(localStorage.getItem(KEY));
  } catch {
    return null;
  }
}

function saveRecord(record) {
  if (record) localStorage.setItem(KEY, JSON.stringify(record));
  else localStorage.removeItem(KEY);
}

/** Route on this device even when the server is reachable. */
export function setAlwaysOnDevice(on) {
  const record = offlineRecord();
  if (record) saveRecord({ ...record, alwaysOnDevice: on });
}

/**
 * Download everything listed in /api/info's `offline` section. `onProgress`
 * gets 0..1. The previous download stays usable until this one completes.
 */
export async function downloadOffline(info, onProgress) {
  const { files } = info.offline;
  const urls = [...ENGINE_FILES, ...files.map((f) => f.url)];
  const total = info.offline.bytes + 600_000; // the engine is about 0.5 MB
  const fetched = [];
  let done = 0;
  for (const url of urls) {
    const response = await fetch(url, { cache: "no-store" });
    if (!response.ok) throw new Error(`Download failed (HTTP ${response.status})`);
    const blob = await response.blob();
    fetched.push([url, blob, response.headers.get("Content-Type") ?? ""]);
    done += blob.size;
    onProgress(Math.min(done / total, 1));
  }
  const cache = await caches.open(CACHE);
  for (const [url, blob, type] of fetched) {
    await cache.put(url, new Response(blob, { headers: { "Content-Type": type } }));
  }
  saveRecord({
    files: files.map((f) => f.name),
    bytes: done,
    region: info.region.name,
    timezone: info.region.timezone,
    savedAt: Date.now(),
    alwaysOnDevice: offlineRecord()?.alwaysOnDevice ?? false,
  });
  stopEngine(); // the next request loads the new files
}

export async function removeOffline() {
  stopEngine();
  saveRecord(null);
  await caches.delete(CACHE);
}

// ------------------------------------------------------------------ engine

let worker = null;
let nextId = 0;
const pending = new Map();

function stopEngine() {
  worker?.terminate();
  worker = null;
  for (const { reject } of pending.values()) reject(new Error("The offline engine was restarted"));
  pending.clear();
}

function startEngine(record) {
  worker = new Worker(new URL("./engine-worker.js", import.meta.url), { type: "module" });
  worker.addEventListener("message", ({ data }) => {
    const call = pending.get(data.id);
    pending.delete(data.id);
    call?.resolve(data);
  });
  worker.addEventListener("error", () => {
    const failed = [...pending.values()];
    stopEngine();
    failed.forEach(({ reject }) => reject(new Error("The offline engine could not start")));
  });
  worker.postMessage({ type: "load", files: record.files, region: record.region, timezone: record.timezone });
}

/** Whether a GET to `path` should go to the device: always, or because the server is unreachable. */
export function deviceFirst() {
  return Boolean(offlineRecord()?.alwaysOnDevice);
}

/**
 * Answer a trip endpoint on this device. Resolves with the response body (as
 * the server would send it, plus "engine": "device"); rejects with the
 * server's error message.
 */
export function requestOnDevice(path, params) {
  const record = offlineRecord();
  if (!record) return Promise.reject(new Error("Offline maps are not downloaded"));
  if (!worker) startEngine(record);
  const id = ++nextId;
  return new Promise((resolve, reject) => {
    pending.set(id, { resolve, reject });
    worker.postMessage({ type: "request", id, path, params });
  }).then(({ status, body }) => {
    if (status !== 200) throw new Error(body.error || `Offline request failed (${status})`);
    return body;
  });
}

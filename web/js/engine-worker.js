// Runs the C++ routing engine, compiled to WebAssembly (src/offline/), off the
// main thread. Messages: {type: "load", files, region, timezone} once, then
// {type: "request", id, path, params}; every request is answered with
// {id, status, body}, the same JSON the server would send.

import createEngine from "../offline/umbra-engine.mjs";

const CACHE = "umbra-offline";
let engine = null;
let ready = null;

/** The downloaded copy; the network only if it is missing. */
async function readText(url) {
  const cached = await (await caches.open(CACHE)).match(url);
  const response = cached ?? (await fetch(url));
  if (!response.ok) throw new Error(`Missing offline file ${url}`);
  return response.text();
}

/** Call an engine function with string arguments; it returns {status, body}. */
function call(fn, ...args) {
  const pointers = args.map((text) => engine.stringToNewUTF8(text));
  try {
    return JSON.parse(engine.UTF8ToString(fn(...pointers)));
  } finally {
    pointers.forEach((p) => engine._free(p));
  }
}

function check(result) {
  if (result.status !== 200) throw new Error(result.body.error);
}

async function load({ files, region, timezone }) {
  engine = await createEngine();
  // One file at a time, so each text can be freed before the next is read.
  for (const name of files) {
    check(call(engine._umbra_add, name, await readText(`/map-data/${name}.json`)));
  }
  check(call(engine._umbra_finish, region, timezone));
}

self.addEventListener("message", async ({ data }) => {
  if (data.type === "load") {
    ready = load(data);
    ready.catch(() => {}); // reported to each request below
    return;
  }
  let reply;
  try {
    await ready;
    reply = call(engine._umbra_request, data.path, JSON.stringify(data.params));
  } catch (err) {
    reply = { status: 503, body: { error: `Offline maps could not be loaded: ${err.message}` } };
  }
  self.postMessage({ id: data.id, ...reply });
});

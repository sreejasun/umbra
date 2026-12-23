// Unit tests for the assistant's event-stream parser: `node --test tests/web`
import assert from "node:assert/strict";
import { test } from "node:test";

import { SseParser } from "../../web/js/sse.js";

test("assembles events split across network chunks", () => {
  const parser = new SseParser();
  const stream = 'event: tool\ndata: {"name":"plan_walk"}\n\nevent: text\ndata: {"text":"Hi"}\n\n';
  const events = [];
  for (let i = 0; i < stream.length; i += 5) events.push(...parser.feed(stream.slice(i, i + 5)));
  assert.deepEqual(events, [
    { event: "tool", data: '{"name":"plan_walk"}' },
    { event: "text", data: '{"text":"Hi"}' },
  ]);
});

test("handles CRLF, default event names and multi-line data", () => {
  const parser = new SseParser();
  assert.deepEqual(parser.feed("data: a\r\ndata: b\r\n\r\n: comment\n\n"), [{ event: "message", data: "a\nb" }]);
  assert.deepEqual(parser.feed("event: done\ndata:{}"), [], "incomplete until the blank line");
  assert.deepEqual(parser.feed("\n\n"), [{ event: "done", data: "{}" }]);
});

// Display formatting helpers.
import assert from "node:assert/strict";
import { test } from "node:test";

import { plainText } from "../../web/js/format.js";

test("plainText drops Markdown the chat would show literally", () => {
  assert.equal(plainText("Tap **Start** at the bottom."), "Tap Start at the bottom.");
  assert.equal(plainText("## Options\n- Step-free"), "Options\n- Step-free");
  assert.equal(plainText("3 * 4 = 12, C# and snake_case stay"), "3 * 4 = 12, C# and snake_case stay");
});

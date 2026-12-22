// Help & Ask Umbra (#/assistant): quick links to settings, plus a chat with the
// server's assistant (Groq), which plans trips with Umbra's engine and can
// operate the app. The chat remembers earlier turns until "New chat".

import { api } from "./api.js";
import { plainText } from "./format.js";

const $ = (id) => document.getElementById(id);

const MAX_HISTORY = 12; // messages sent back for follow-up questions (server limit)

/** What the user sees while a tool runs. */
const TOOL_STATUS = {
  search_places: "Searching the map…",
  plan_walk: "Planning a walk…",
  plan_drive: "Planning a drive…",
  get_weather: "Checking the weather…",
  best_departure: "Comparing departure times…",
  find_water: "Finding water…",
  save_place: "Saving the place…",
  set_route_options: "Changing route options…",
  open_screen: "Opening…",
  start_navigation: "Getting navigation ready…",
};

export class AssistantPanel {
  /**
   * @param {object} handlers
   *   onRoute(route)       the assistant planned a route: show it on the map
   *   onAction(action)     apply an app action ({type: "open" | "options" | "placesChanged", ...})
   *   onNavigate()         start navigation for the route on the map
   *   getContext()         {position, trip, settings, utcOffsetMinutes} for the request
   *   needsSignIn()        true if the user must sign in first
   *   openSignIn()
   */
  constructor({ onRoute, onAction, onNavigate, getContext, needsSignIn, openSignIn }) {
    Object.assign(this, { onRoute, onAction, onNavigate, getContext, needsSignIn, openSignIn });
    this.log = $("assistant-log");
    this.history = [];
    $("assistant-form").hidden = false;
    $("assistant-new").hidden = false;
    $("assistant-form").addEventListener("submit", (e) => {
      e.preventDefault();
      this.ask();
    });
    $("assistant-new").addEventListener("click", () => this.reset());
  }

  /** Called when the assistant screen is shown. */
  show() {
    $("assistant-input").focus();
  }

  reset() {
    this.history = [];
    this.log.replaceChildren($("assistant-intro"));
    $("assistant-input").focus();
  }

  add(role, text) {
    const item = document.createElement("li");
    item.className = `assistant__msg assistant__msg--${role}`;
    item.textContent = text; // model output is plain text: never innerHTML
    this.log.append(item);
    this.scroll();
    return item;
  }

  scroll() {
    this.log.scrollTop = this.log.scrollHeight;
  }

  async ask() {
    const input = $("assistant-input");
    const question = input.value.trim();
    if (!question) return;
    if (this.needsSignIn()) {
      this.openSignIn();
      return;
    }
    input.value = "";
    this.add("user", question);
    const reply = this.add("bot", "Thinking…");
    reply.classList.add("is-pending");
    $("assistant-send").disabled = true;
    let text = "";
    try {
      const answer = await api.ask(
        { question, history: this.history, ...this.getContext() },
        {
          onTool: (name) => {
            text = ""; // anything written before a tool call is a preamble
            reply.textContent = TOOL_STATUS[name] ?? "Working…";
          },
          onText: (piece) => {
            text += piece;
            reply.classList.remove("is-pending");
            reply.textContent = plainText(text);
            this.scroll();
          },
        },
      );
      reply.textContent = plainText(answer.answer);
      this.remember(question, answer.answer);
      if (answer.route?.found) this.onRoute(answer.route);
      for (const action of answer.actions ?? []) {
        if (action.type === "navigate") this.addButton("Start navigation", this.onNavigate);
        else this.onAction(action);
      }
    } catch (err) {
      reply.textContent = err.message;
    } finally {
      reply.classList.remove("is-pending");
      $("assistant-send").disabled = false;
      this.scroll();
    }
  }

  remember(question, answer) {
    this.history.push({ role: "user", content: question }, { role: "assistant", content: answer.slice(0, 2000) });
    this.history = this.history.slice(-MAX_HISTORY);
  }

  addButton(label, onClick) {
    const item = document.createElement("li");
    item.className = "assistant__actions";
    const button = document.createElement("button");
    button.type = "button";
    button.className = "btn btn--primary";
    button.textContent = label;
    button.addEventListener("click", onClick);
    item.append(button);
    this.log.append(item);
  }
}

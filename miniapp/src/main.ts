/**
 * 我的此刻: the moments Tikpal Voice's 此刻 kept (a face mask, a foot soak, a tea break, a nap; one record a run), drawn
 * as this week day by day, each scene's count and minutes, the last five weeks and the last 30 days' shares, and the
 * latest ones. It only reads: records.list through the bridge, nothing else leaves the page.
 *
 * It starts once the app has said where it runs (watchEnv: language, look, the room under the capsule) and draws
 * again when that changes, from what it already read.
 */
import { BridgeError, call, watchEnv, type MiniappEnv } from "@tikpal/miniapp";
import { ring, type Tone } from "@tikpal/miniapp/components";
import { SCENES, words, type Scene } from "./i18n.js";
import { icon } from "./icons.js";
import { KIND, oldestNeeded, summarize, toMoment, type Moment } from "./moments.js";
import "./app.css";

const root = document.getElementById("root")!;
/** The same colours as the app's own blocks (components.css), so the ring and the dots agree. */
const TONE: Record<Scene, Tone> = { mask: "mine", foot: "focus", tea: "sun", nap: "sleep" };
/** At most this many pages of 50: the five weeks the page shows, with room to spare. */
const MAX_PAGES = 6;

type State = { kind: "loading" } | { kind: "ready"; moments: Moment[] } | { kind: "failed"; error: unknown };
let env: MiniappEnv;
let state: State = { kind: "loading" };

function el<K extends keyof HTMLElementTagNameMap>(tag: K, text?: string, className?: string) {
  const node = document.createElement(tag);
  if (text !== undefined) node.textContent = text;
  if (className) node.className = className;
  return node;
}

async function read(): Promise<Moment[]> {
  const since = oldestNeeded(new Date()).getTime();
  const moments: Moment[] = [];
  let cursor: string | undefined;
  for (let page = 0; page < MAX_PAGES; page++) {
    const list = await call("records.list", cursor ? { kind: KIND, cursor } : { kind: KIND });
    for (const r of list.items) {
      const m = toMoment(r);
      if (m) moments.push(m);
    }
    const last = list.items[list.items.length - 1];
    if (!list.next || !last || Date.parse(last.at) < since) break;
    cursor = list.next;
  }
  return moments;
}

function load() {
  state = { kind: "loading" };
  render();
  read().then(
    (moments) => {
      state = { kind: "ready", moments };
      render();
    },
    (error: unknown) => {
      state = { kind: "failed", error };
      render();
    },
  );
}

function failedView(error: unknown) {
  const w = words(env.locale);
  const e = error instanceof BridgeError ? error : null;
  if (e?.code === "SERVER" && e.serverCode === "RECORDS_OFF") return emptyView(w.recordsOff);
  const text =
    e?.code === "OFFLINE" ? w.offline
    : e?.code === "SIGNED_OUT" ? w.signedOut
    : e?.code === "NOT_DECLARED" ? w.denied
    : e?.code === "UNSUPPORTED" ? w.update
    : w.failed;
  const box = el("section", undefined, "card notice");
  const again = el("button", w.retry, "secondary");
  again.addEventListener("click", load);
  box.append(el("p", text, "error"), again);
  return box;
}

function emptyView(text?: string) {
  const w = words(env.locale);
  const box = el("section", undefined, "card empty");
  const flower = icon("mask", 56);
  flower.classList.add("tone-mask");
  box.append(flower, el("h2", w.emptyTitle), el("p", text ?? w.emptyText));
  if (!text) {
    const tries = el("ul", undefined, "tries");
    for (const t of w.emptyTry) tries.append(el("li", t));
    box.append(tries);
  }
  return box;
}

function weekStrip(week: ReturnType<typeof summarize>["week"]) {
  const w = words(env.locale);
  const row = el("div", undefined, "week");
  week.forEach((day, i) => {
    const col = el("div", undefined, "day" + (day.today ? " today" : "") + (day.future ? " future" : ""));
    const pearl = el("div", undefined, "pearl" + (day.scenes.length ? " done" : ""));
    const dots = el("div", undefined, "dots");
    for (const s of day.scenes.slice(0, 4)) dots.append(el("i", undefined, "tone-" + s));
    pearl.append(dots);
    col.append(pearl, el("span", w.days[i], "label"));
    row.append(col);
  });
  return row;
}

/** Five weeks of pearls, deeper for more minutes; the legend in the page's words. */
function fiveWeeks(weeks: ReturnType<typeof summarize>["weeks"]) {
  const w = words(env.locale);
  const box = el("section", undefined, "card weeks");
  box.append(el("h2", w.month));
  const grid = el("div", undefined, "grid");
  for (const d of w.days) grid.append(el("span", d, "label"));
  for (const row of weeks)
    for (const cell of row) {
      const level = cell.minutes <= 0 ? 0 : cell.minutes <= 15 ? 1 : cell.minutes <= 30 ? 2 : cell.minutes <= 50 ? 3 : 4;
      grid.append(el("i", undefined, `l${level}` + (cell.today ? " today" : "") + (cell.future ? " future" : "")));
    }
  const legend = el("div", undefined, "legend");
  legend.append(el("span", w.less));
  for (let l = 0; l <= 4; l++) legend.append(el("i", undefined, "l" + l));
  legend.append(el("span", w.more));
  box.append(grid, legend);
  return box;
}

function sceneTiles(scenes: ReturnType<typeof summarize>["scenes"]) {
  const w = words(env.locale);
  const grid = el("div", undefined, "scenes");
  for (const s of SCENES) {
    const tile = el("div", undefined, "card tile");
    const art = icon(s, 34);
    art.classList.add("tone-" + s);
    const n = scenes[s];
    tile.append(
      art,
      el("strong", w.scene[s].name),
      el("span", w.scene[s].what, "what"),
      el("span", n.runs ? `${w.times(n.runs)} · ${w.duration(n.minutes)}` : "—", "count"),
    );
    grid.append(tile);
  }
  return grid;
}

function recentList(recent: Moment[]) {
  const w = words(env.locale);
  const date = new Intl.DateTimeFormat(w.intl, { month: "short", day: "numeric" });
  const weekday = new Intl.DateTimeFormat(w.intl, { weekday: "short" });
  const time = new Intl.DateTimeFormat(w.intl, { hour: "2-digit", minute: "2-digit" });
  const eastern = env.locale === "zh-Hans" || env.locale === "ja";
  const when = (d: Date) =>
    eastern ? `${date.format(d)} ${weekday.format(d)} ${time.format(d)}` : `${weekday.format(d)}, ${date.format(d)} · ${time.format(d)}`;
  const list = el("ul", undefined, "card recent");
  for (const m of recent) {
    const li = el("li");
    const art = icon(m.scene, 26);
    art.classList.add("tone-" + m.scene);
    const text = el("div", undefined, "text");
    text.append(el("span", `${w.scene[m.scene].name} · ${w.scene[m.scene].what}`), el("small", when(m.at)));
    li.append(art, text, el("span", m.completed ? w.duration(m.minutes) : w.stopped(m.minutes, m.planned), m.completed ? "mins" : "mins early"));
    list.append(li);
  }
  return list;
}

function render() {
  const w = words(env.locale);
  const head = el("header");
  head.append(el("h1", w.title));
  if (state.kind === "loading") {
    root.replaceChildren(head, el("p", w.loading, "lead"));
    return;
  }
  if (state.kind === "failed") {
    root.replaceChildren(head, failedView(state.error));
    return;
  }
  if (!state.moments.length) {
    root.replaceChildren(head, emptyView());
    return;
  }
  const sum = summarize(state.moments, new Date());
  head.append(el("p", sum.weekRuns ? w.weekLead(sum.weekMinutes, sum.weekRuns) : w.weekEmpty, "lead"));
  const parts: Node[] = [head, weekStrip(sum.week), sceneTiles(sum.scenes)];
  parts.push(fiveWeeks(sum.weeks));
  const shared = SCENES.filter((s) => sum.shares[s] > 0);
  const total = shared.reduce((a, s) => a + sum.shares[s], 0);
  if (total > 0) {
    parts.push(
      ring({
        title: w.share,
        items: shared.map((s) => ({ label: w.scene[s].name, value: sum.shares[s], tone: TONE[s] })),
        center: { value: String(total), label: w.minutesUnit },
      }),
    );
  }
  parts.push(el("h2", w.recent, "section"), recentList(sum.recent), el("p", w.note, "note"));
  root.replaceChildren(...parts);
}

// No top-level await: Android's system WebView can be as old as Chrome 87, which has none.
void watchEnv((next) => {
  env = next;
  render();
}).then((first) => {
  env = first;
  load();
});

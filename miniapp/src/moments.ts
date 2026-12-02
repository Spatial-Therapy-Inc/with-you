/**
 * The records Tikpal Voice's 此刻 keeps (app.json's records: withyou.session, one a run) and what the page draws from
 * them: this week day by day, each scene's count and minutes, the last five weeks, the last 30 days' shares, the latest
 * ones. Pure: the page reads the records through the bridge and hands them here.
 */
import { SCENES, type Scene } from "./i18n.js";

export const KIND = "withyou.session";

export type Moment = { id: string; at: Date; scene: Scene; minutes: number; planned: number; completed: boolean };

/** A record as the bridge gives it; anything not shaped as app.json says is left out. */
export function toMoment(r: { id: string; at: string; kind: string; data: Record<string, unknown> }): Moment | null {
  const d = r.data;
  const at = new Date(r.at);
  if (r.kind !== KIND || isNaN(at.getTime())) return null;
  if (!SCENES.includes(d.scene as Scene)) return null;
  if (typeof d.minutes !== "number" || typeof d.planned !== "number" || typeof d.completed !== "boolean") return null;
  return { id: r.id, at, scene: d.scene as Scene, minutes: Math.max(0, Math.round(d.minutes)), planned: Math.round(d.planned), completed: d.completed };
}

const DAY = 86400000;
/** Midnight of `d`'s day, here. */
export const dayStart = (d: Date) => new Date(d.getFullYear(), d.getMonth(), d.getDate());
/** Monday 00:00 of `d`'s week, here. */
export function weekStart(d: Date): Date {
  const day = dayStart(d);
  return new Date(day.getFullYear(), day.getMonth(), day.getDate() - ((day.getDay() + 6) % 7));
}
const addDays = (d: Date, n: number) => new Date(d.getFullYear(), d.getMonth(), d.getDate() + n);
const ymd = (d: Date) =>
  `${d.getFullYear()}-${String(d.getMonth() + 1).padStart(2, "0")}-${String(d.getDate()).padStart(2, "0")}`;

export type Summary = {
  /** Monday to Sunday of this week: the scenes done each day (in order), and whether it is today or still to come. */
  week: { scenes: Scene[]; minutes: number; today: boolean; future: boolean }[];
  weekMinutes: number;
  weekRuns: number;
  /** This week, per scene. */
  scenes: Record<Scene, { runs: number; minutes: number }>;
  /** Five weeks, Monday four weeks back first, each Monday to Sunday: the minutes of each day. */
  weeks: { minutes: number; today: boolean; future: boolean }[][];
  /** The last 30 days' minutes per scene. */
  shares: Record<Scene, number>;
  /** Newest first. */
  recent: Moment[];
};

export function summarize(moments: Moment[], now: Date): Summary {
  const monday = weekStart(now);
  const today = dayStart(now);
  const week = Array.from({ length: 7 }, (_, i) => {
    const d = addDays(monday, i);
    return { scenes: [] as Scene[], minutes: 0, today: d.getTime() === today.getTime(), future: d > today };
  });
  const scenes = Object.fromEntries(SCENES.map((s) => [s, { runs: 0, minutes: 0 }])) as Summary["scenes"];
  const shares = Object.fromEntries(SCENES.map((s) => [s, 0])) as Summary["shares"];
  const calStart = addDays(monday, -28);
  const weeks = Array.from({ length: 5 }, (_, r) =>
    Array.from({ length: 7 }, (_, c) => {
      const d = addDays(calStart, r * 7 + c);
      return { minutes: 0, today: d.getTime() === today.getTime(), future: d > today };
    }),
  );
  const index = new Map<string, { minutes: number }>();
  weeks.forEach((row, r) => row.forEach((cell, c) => index.set(ymd(addDays(calStart, r * 7 + c)), cell)));
  const since30 = addDays(today, -29);
  let weekMinutes = 0;
  let weekRuns = 0;
  const sorted = moments.slice().sort((a, b) => b.at.getTime() - a.at.getTime());
  for (const m of sorted) {
    const day = dayStart(m.at);
    if (day >= monday && day <= today) {
      const w = week[Math.round((day.getTime() - monday.getTime()) / DAY)];
      if (w) {
        w.scenes.unshift(m.scene); // oldest first within the day
        w.minutes += m.minutes;
      }
      scenes[m.scene].runs += 1;
      scenes[m.scene].minutes += m.minutes;
      weekMinutes += m.minutes;
      weekRuns += 1;
    }
    const cell = index.get(ymd(day));
    if (cell) cell.minutes += m.minutes;
    if (day >= since30 && day <= today) shares[m.scene] += m.minutes;
  }
  return {
    week,
    weekMinutes,
    weekRuns,
    scenes,
    weeks,
    shares,
    recent: sorted.slice(0, 8),
  };
}

/** How far back the page needs records: the calendar's first day. */
export const oldestNeeded = (now: Date) => addDays(weekStart(now), -28);

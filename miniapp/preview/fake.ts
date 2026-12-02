// Pretend records for the browser preview: five weeks of 此刻 as Tikpal Voice would have kept them (withyou.session,
// app.json's records), in pages of 50 the way the server gives them, newest first. The panel's switches show the page
// with records, with none, and before the user agreed to keep them (RECORDS_OFF).
import type { FakeHandlers, Switches } from "@tikpal/miniapp/preview";

export const switches: Switches = { 记录: ["有", "空", "没答应记"] };

type Item = { id: string; kind: string; at: string; data: Record<string, unknown> };

function sample(): Item[] {
  const scenes = [
    { scene: "mask", planned: 15, hour: 21 },
    { scene: "foot", planned: 20, hour: 22 },
    { scene: "tea", planned: 3, hour: 15 },
    { scene: "nap", planned: 20, hour: 13 },
  ];
  const now = new Date();
  const items: Item[] = [];
  let seed = 7;
  const rand = () => ((seed = (seed * 9301 + 49297) % 233280) / 233280);
  for (let back = 0; back < 40; back++) {
    for (const s of scenes) {
      if (rand() > (s.scene === "tea" ? 0.45 : 0.3)) continue;
      const at = new Date(now.getFullYear(), now.getMonth(), now.getDate() - back, s.hour, Math.floor(rand() * 50));
      if (at > now) continue;
      const completed = rand() > 0.12;
      const minutes = completed ? s.planned : Math.max(1, Math.floor(s.planned * rand()));
      items.push({ id: `r${back}-${s.scene}`, kind: "withyou.session", at: at.toISOString(), data: { scene: s.scene, minutes, planned: s.planned, completed } });
    }
  }
  return items.sort((a, b) => b.at.localeCompare(a.at));
}

export const handlers: FakeHandlers = {
  "records.list": (params, ctx) => {
    if (ctx.switches.记录 === "没答应记") throw { code: "SERVER", status: 409, serverCode: "RECORDS_OFF" };
    const all = ctx.switches.记录 === "空" ? [] : sample().filter((r) => !params.kind || r.kind === params.kind);
    const from = params.cursor ? Number(params.cursor) : 0;
    const page = all.slice(from, from + 50);
    return { items: page, next: from + 50 < all.length ? String(from + 50) : null };
  },
};

/**
 * The four scenes as fine line drawings, the way the round screen shows them: a camellia, water's rings, a cup of tea,
 * a cloud with the dawn under it. Drawn in currentColor so the page's CSS colours them; no styles inside (the CSP
 * allows none inline).
 */
import type { Scene } from "./i18n.js";

const NS = "http://www.w3.org/2000/svg";

function petals(): string {
  let d = "";
  for (let i = 0; i < 5; i++) {
    const a = (i * 72 - 90) * (Math.PI / 180);
    const x = 24 + Math.cos(a) * 9;
    const y = 24 + Math.sin(a) * 9;
    const rot = i * 72;
    d += `<ellipse cx="${x.toFixed(2)}" cy="${y.toFixed(2)}" rx="6.2" ry="8.6" transform="rotate(${rot} ${x.toFixed(2)} ${y.toFixed(2)})"/>`;
  }
  return d + `<circle cx="24" cy="24" r="3.2"/>`;
}

const SHAPES: Record<Scene, string> = {
  mask: petals(),
  foot: `<ellipse cx="24" cy="26" rx="18" ry="7"/><ellipse cx="24" cy="26" rx="11" ry="4.2"/><ellipse cx="24" cy="26" rx="4.5" ry="1.8"/><path d="M24 8c-3 4-3 7 0 10"/>`,
  tea: `<path d="M10 20h24v6a12 12 0 0 1-24 0z"/><path d="M34 22h3a4 4 0 0 1 0 8h-4"/><path d="M8 40h28"/><path d="M18 9c-2 3 2 5 0 8"/><path d="M25 9c-2 3 2 5 0 8"/>`,
  nap: `<path d="M13 27a7 7 0 0 1 2-13.6A9 9 0 0 1 32 15a6 6 0 0 1 3 12z"/><path d="M8 38h32"/><path d="M14 33a10 10 0 0 1 20 0"/>`,
};

/** An <svg> of the scene, `size` CSS pixels square. */
export function icon(scene: Scene, size = 32): SVGSVGElement {
  const svg = document.createElementNS(NS, "svg");
  svg.setAttribute("viewBox", "0 0 48 48");
  svg.setAttribute("width", String(size));
  svg.setAttribute("height", String(size));
  svg.setAttribute("fill", "none");
  svg.setAttribute("stroke", "currentColor");
  svg.setAttribute("stroke-width", "1.6");
  svg.setAttribute("stroke-linecap", "round");
  svg.setAttribute("stroke-linejoin", "round");
  svg.setAttribute("aria-hidden", "true");
  svg.innerHTML = SHAPES[scene];
  return svg;
}

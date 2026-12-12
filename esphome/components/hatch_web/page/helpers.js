"use strict";
const D = /*DATA*/{}/*END*/;
/* ---------- small things ---------- */
const $ = (s, r = document) => r.querySelector(s);
const esc = (s) => String(s ?? "").replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const svg = (d, f) => `<svg viewBox="0 0 24 24" aria-hidden="true"${f ? ' class="f"' : ""}>${d.split("|").map((p) => (p[0] === "c" ? `<circle ${p.slice(1).replace(/(\w+)=([\d.]+)/g, '$1="$2"')}/>` : `<path d="${p}"/>`)).join("")}</svg>`;
// Where the Hatch gets its power: a cable, its charging base, or its battery (with the level). Null on a Hatch
// with no battery (a Rest) and until the reading is there.
const battSvg = (pct, bolt) => { const n = Math.round(pct), wide = n > 99, x = bolt ? (wide ? 11.4 : 11) : 14; return `<svg class="bat" viewBox="0 0 31 15" aria-hidden="true"><rect class="bo" width="28" height="15" rx="4.6"/><svg width="${((28 * Math.max(8, Math.min(100, pct))) / 100).toFixed(1)}" height="15"><rect class="lv" width="28" height="15" rx="4.6"/></svg><rect class="bn" x="29.2" y="4.6" width="1.8" height="5.8" rx=".9"/><text x="${x}" y="11.3"${bolt && wide ? ' class="s"' : ""}>${n}</text>${bolt ? `<path class="bz" d="M${wide ? 23.6 : 22.4} 2.6l-3.5 5.6h2.5l-.9 4.2 3.7-5.8h-2.6z"/>` : ""}</svg>`; };
// "about 40 min", "about 6 h 30 min": an estimate is not told to the minute.
const fmtAbout = (min) => { const m = min < 90 ? Math.max(5, Math.round(min / 5) * 5) : Math.round(min / 30) * 30; return m < 60 ? `${m} min` : `${Math.floor(m / 60)} h${m % 60 ? ` ${m % 60} min` : ""}`; };
// The header shows the level always, green while the Hatch has power; Settings says which, and while it charges how
// long a full charge is away (the Hatch's estimate).
function powerOf(s) {
  const p = s.power || {}, n = p.battery;
  if (n == null) return null;
  // A Hatch on its base reports "battery" for a few seconds now and then: the header does not blink with it.
  if (p.ext || p.wireless) S.powerAt = Date.now();
  const on = !!(p.ext || p.wireless) || Date.now() - (S.powerAt || 0) < 30000;
  const more = p.full_min > 0 ? `Full in about ${fmtAbout(p.full_min)}` : on && p.charging === false && n < 100 ? "Not charging" : "";
  return { icon: battSvg(n, p.charging === true || (on && p.charging === undefined)), text: `${p.ext ? "Plugged in" : p.wireless ? "On its base" : on ? "On power" : "On battery"} · ${n}%`, more, short: `${n}%`, low: !on && n <= 20, chg: on };
}
const I = {
  mic: svg("M12 3a3 3 0 0 0-3 3v6a3 3 0 0 0 6 0V6a3 3 0 0 0-3-3z|M5 11a7 7 0 0 0 14 0|M12 18v3"),
  back: svg("M15 5l-7 7 7 7"), plus: svg("M12 5v14M5 12h14"), dots: svg("ccx=12 cy=5 r=1.6|ccx=12 cy=12 r=1.6|ccx=12 cy=19 r=1.6", 1),
  play: svg("M8 5v14l11-7z", 1), pause: svg("M6 5h4v14H6zm8 0h4v14h-4z", 1), note: svg("M12 3v10.55A4 4 0 1 0 14 17V7h4V3h-6z", 1),
  vol: svg("M4 9v6h4l5 4V5L8 9H4z|M16.5 8.5a5 5 0 0 1 0 7|M19 6a8.5 8.5 0 0 1 0 12"), mute: svg("M4 9v6h4l5 4V5L8 9H4z|M17 9l5 6M22 9l-5 6"),
  timer: svg("ccx=12 cy=13.5 r=7.5|M12 9.5v4l2.5 2|M9.5 2.5h5"), pencil: svg("M4 20h4L19 9l-4-4L4 16v4z"), trash: svg("M5 7h14M9 7V4h6v3M7 7l1 13h8l1-13"),
  up: svg("M12 19V5M6 11l6-6 6 6"), down: svg("M12 5v14M6 13l6 6 6-6"), cal: svg("M5 6h14v14H5zM5 10h14M9 3v4M15 3v4"),
  ring: svg("ccx=12 cy=12 r=8.5|ccx=12 cy=12 r=3"), cog: svg("M4 7h9M17 7h3M4 12h3M11 12h9M4 17h11M19 17h1|ccx=15 cy=7 r=2|ccx=9 cy=12 r=2|ccx=17 cy=17 r=2"),
  bulb: svg("M9 18h6M10 21h4M12 3a6 6 0 0 0-3.5 10.9c.6.5 1 1.3 1 2.1h5c0-.8.4-1.6 1-2.1A6 6 0 0 0 12 3z"), bulboff: svg("M9 18h6M10 21h4M8 13.2A6 6 0 0 1 8 6.5M10.5 3.2A6 6 0 0 1 15.5 13.9M4 4l16 16"),
  refresh: svg("M19 12a7 7 0 1 1-2.2-5.1M19 4v4h-4"), lock: svg("M6 11h12v9H6zM8.5 11V8a3.5 3.5 0 0 1 7 0v3"), clock: svg("ccx=12 cy=12 r=8.5|M12 7.5V12l3 2"),
  sun: svg("ccx=12 cy=12 r=3.5|M12 3v2M12 19v2M3 12h2M19 12h2M5.6 5.6L7 7M17 17l1.4 1.4M18.4 5.6L17 7M7 17l-1.4 1.4"), x: svg("M6 6l12 12M18 6L6 18"),
  music: svg("M9 18V6l10-2v12|ccx=6.5 cy=18 r=2.5|ccx=16.5 cy=16 r=2.5"), moon: svg("M20 14.5A8 8 0 0 1 9.5 4a7 7 0 1 0 10.5 10.5z"), power: svg("M12 4v8M7 6.5a7 7 0 1 0 10 0"),
  go: svg("M9 5l7 7-7 7"), wifi: svg("M4.5 10a11 11 0 0 1 15 0|M7.8 13.4a6.2 6.2 0 0 1 8.4 0|ccx=12 cy=17.3 r=1.1"), info: svg("ccx=12 cy=12 r=8.5|M12 11v5.5|M12 7.6v.4"),
  list: svg("M9 7h10M9 12h10M9 17h10M5 7h.5M5 12h.5M5 17h.5"), get: svg("M12 4v11M7 10.5l5 5 5-5M5 20h14"),
};
const GAMMA = 2.8;
const fromEsp = (c) => c.map((v) => Math.round(255 * Math.pow(Math.max(0, Math.min(255, v)) / 255, GAMMA)));
const toEsp = (c) => c.map((v) => Math.round(255 * Math.pow(Math.max(0, Math.min(255, v)) / 255, 1 / GAMMA)));
const RAINBOW_CSS = "linear-gradient(180deg,#8a3cff,#2f6bff,#22d37a,#ffd84a,#ff8a2a,#ff3b3b)";
const CANDLE_CSS = "radial-gradient(circle at 50% 70%,#ffe9a8,#ff9a2a 50%,#b93b0a)", OCEAN_CSS = "linear-gradient(180deg,#1436c9,#14a3ad,#46d69c)", BREATH_CSS = "radial-gradient(circle,var(--c) 30%,transparent 72%)", SOUND_CSS = "url(data:image/svg+xml,%3Csvg%20xmlns=%27http://www.w3.org/2000/svg%27%20viewBox=%270%200%2024%2024%27%20fill=%27none%27%20stroke-linecap=%27round%27%20stroke-linejoin=%27round%27%3E%3Cg%20stroke=%27%230008%27%20stroke-width=%273.6%27%3E%3Cpath%20d=%27M4%209.5h3l4.5-4v13l-4.5-4H4z%27/%3E%3Cpath%20d=%27M15%209a4.2%204.2%200%200%201%200%206M17.8%206.5a8%208%200%200%201%200%2011%27/%3E%3C/g%3E%3Cg%20stroke=%27%23fff%27%20stroke-width=%271.8%27%3E%3Cpath%20d=%27M4%209.5h3l4.5-4v13l-4.5-4H4z%27%20fill=%27%23fff%27/%3E%3Cpath%20d=%27M15%209a4.2%204.2%200%200%201%200%206M17.8%206.5a8%208%200%200%201%200%2011%27/%3E%3C/g%3E%3C/svg%3E) center/62% no-repeat,var(--c)";
// [name, its own colors as CSS ("" for an effect in the light's own color), how a dot in the light's color shows it].
const AURORA_CSS = "linear-gradient(180deg,#22d36a,#19b3c9,#8a3cff)", SUNSET_CSS = "linear-gradient(180deg,#ff8a2a,#ff3b7a,#8a3cd9)", TWINKLE_CSS = "radial-gradient(circle at 30% 32%,#fff 0 9%,transparent 10%),radial-gradient(circle at 68% 62%,#fff 0 7%,transparent 8%),var(--c)";
const SKIN_CSS = "linear-gradient(180deg,#ff9a52,#ff7338,#f05224)", DRIFT_CSS = "linear-gradient(180deg,#ff1f0a,#cc1408,#8c0812)", MIST_CSS = "linear-gradient(180deg,#4ce6dc,#8ff5e8,#3ca8f5)", MASSAGE_CSS = "linear-gradient(180deg,#ff3b9a,#f25cb8,#d42472)",
  DEW_CSS = "linear-gradient(180deg,#a878ff,#cfb2ff,#7e5cf5)", GLORY_CSS = "linear-gradient(180deg,#ff8c47,#ffb36b,#ff6b38)", AMETHYST_CSS = "linear-gradient(180deg,#8c24ff,#b84dff,#5e14d9)", BLOSSOM_CSS = "linear-gradient(180deg,#52f27a,#9cffb3,#38cc64)";
const FX = { rainbow: ["Rainbow", RAINBOW_CSS], candle: ["Candle", CANDLE_CSS], ocean: ["Ocean", OCEAN_CSS], aurora: ["Aurora", AURORA_CSS], sunset: ["Sunset", SUNSET_CSS],
  skin_to_skin: ["Skin to Skin", SKIN_CSS], silent_drift: ["Silent Drift", DRIFT_CSS], coastal_mist: ["Coastal Mist", MIST_CSS], infant_massage: ["Infant Massage", MASSAGE_CSS],
  morning_dew: ["Morning Dew", DEW_CSS], morning_glory: ["Morning Glory", GLORY_CSS], amethyst: ["Amethyst", AMETHYST_CSS], cherry_blossom: ["Cherry Blossom", BLOSSOM_CSS],
  breathing: ["Breathing", "", BREATH_CSS], twinkle: ["Twinkle", "", TWINKLE_CSS], sound: ["With the sound", "", SOUND_CSS] };
const fx = (l) => (l.effect && l.effect !== "none" && FX[l.effect] ? l.effect : l.rainbow ? "rainbow" : "");
const setFx = (l, k) => { l.effect = k || "none"; l.rainbow = k === "rainbow"; };
// The effects this Hatch has besides the rainbow, in the order they are offered: those with colors of their own, then
// those in the light's own color.
const fxMore = () => { const has = (S.s && S.s.light.effects) || []; return Object.keys(FX).filter((k) => k !== "rainbow" && has.includes(k)); };
const lampCss = (l) => (FX[fx(l)] && FX[fx(l)][1] ? `background:${FX[fx(l)][1]}` : `--c:${cssColor(l.rgbw)}`);
// Effects in the light's own color: a new color keeps them going.
const ownFx = (k) => !!FX[k] && !FX[k][1] && k !== "rainbow";
const fxBody = (l) => (ownFx(fx(l)) ? { effect: fx(l) } : { effect: "none", rainbow: false });
const cssColor = (c) => {
  if (!c) return "#ffe1b0";
  const named = D.colors.find(([, k]) => k.every((v, i) => Math.abs(v - (c[i] || 0)) <= 3));
  if (named) return named[2];
  const [r, g, b, w = 0] = fromEsp(c);
  if (!r && !g && !b) return w ? "#ffffff" : "#2b3460";
  const mix = (x) => Math.round(x + (255 - x) * (w / 255) * 0.75);
  return `rgb(${mix(r)},${mix(g)},${mix(b)})`;
};
const hueToRgbw = (h) => { const f = (n) => { const k = (n + h / 60) % 6; return Math.round(255 * (1 - Math.max(0, Math.min(k, 4 - k, 1)))); }; return toEsp([f(5), f(3), f(1), 0]); };
const rgbwToHue = (c) => {
  if (!c) return 30;
  const [r, g, b] = fromEsp(c), mx = Math.max(r, g, b), mn = Math.min(r, g, b), d = mx - mn;
  if (!d) return 30;
  const h = mx === r ? ((g - b) / d) % 6 : mx === g ? (b - r) / d + 2 : (r - g) / d + 4;
  return Math.round((h * 60 + 360) % 360);
};
const same = (a, b) => JSON.stringify(a) === JSON.stringify(b);
const fmtTime = (h, m) => `${((h + 11) % 12) + 1}:${String(m).padStart(2, "0")} ${h < 12 ? "AM" : "PM"}`;
const fmtClock = (sec) => { const t = Math.max(0, Math.round(sec)), h = Math.floor(t / 3600), m = Math.floor((t % 3600) / 60), x = String(t % 60).padStart(2, "0"); return h ? `${h}:${String(m).padStart(2, "0")}:${x}` : `${m}:${x}`; };
const FADES = [5, 10, 15, 20, 30, 45, 60], SOUND_INS = [1, 2, 3, 5, 10, 15, 20, 30];
const slowOpts = (now, list) => `<option value="0" ${!now ? "selected" : ""}>At once</option>${list.map((m) => `<option value="${m}" ${now === m ? "selected" : ""}>${fmtMin(m)}</option>`).join("")}`;
const fmtMin = (n) => (n >= 60 ? `${Math.floor(n / 60)} hr${n % 60 ? ` ${n % 60} min` : ""}` : `${n} min`);
const fmtLen = (sec) => (sec >= 3600 ? `${Math.floor(sec / 3600)} hr${Math.round((sec % 3600) / 60) ? ` ${Math.round((sec % 3600) / 60)} min` : ""}` : sec >= 60 ? `${Math.round(sec / 60)} min` : "");
const DAYS = ["S", "M", "T", "W", "T", "F", "S"], DAY_NAMES = ["Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday"];
const DURATIONS = [5, 10, 15, 20, 30, 45, 60, 90, 120, 180], TIMERS = [15, 30, 60, 90, 120];

/* ---------- sounds: names for what is on the card ---------- */
const LIB = "hatch-library://";
const prettyName = (file) => {
  let s = file.replace(/\.[a-z0-9]+$/i, "").replace(/_\d{8}$/, "").replace(/^(DVT)?HatchBaby_/, "").replace(/^(Be)?RIOT_?/, "").replace(/^TFB_/, "").replace(/_?(CG|MF)V\d+\b/g, "").replace(/_?SMA_\d+/g, "");
  const rise = /TTR/.test(s);
  s = s.replace(/TTR/g, "").replace(/_/g, " ").replace(/([a-z])([A-Z])/g, "$1 $2").replace(/\s+/g, " ").trim();
  return rise ? `${s} (time to rise)` : s;
};
const guessKind = (file) => (/TTR|Morning|Wake|Rise|Alarm/i.test(file) ? 5 : /Noise|Rain|Creek|Ocean|Wind|Water|Fan|Storm|Stream|Wave/i.test(file) ? 1 : /Stor(y|ies)|Tale/i.test(file) ? 2 : /Meditat|Breath|Calm|Relax/i.test(file) ? 4 : 3);
const SKIP = /^(noSound\.wav|153_testcomplete16\.wav|Yin_for_Quiet_Mind_20200303\.mp3)$/i;
const BASIC = new Map(D.basics.map(([n, p]) => [LIB + p, n])), CLASSIC = new Map(D.classics.map(([n, p]) => [LIB + p, n]));
const HIDE = new Set(D.hide.map((p) => LIB + p));
// What people put on the card themselves: its own group, after the catalogue's. A recording's title is its file name.
const REC = D.kinds.length, KINDS = D.kinds.concat("My recordings"), REC_DIR = "/Recordings";
const isRec = (uri) => uri.startsWith(LIB + REC_DIR + "/");
// One entry of the sound lists, from a file's address.
const entryOf = (uri, dirKind) => {
  if (isRec(uri)) return { uri, name: uri.split("/").pop().replace(/\.[a-z0-9]+$/i, ""), kind: REC, sec: 0, who: "", rec: true };
  const file = decodeURIComponent(uri.split("/").pop() || ""), c = D.catalog[file] || (CAT && CAT.catalog[file]);
  if (BASIC.has(uri)) return { uri, name: BASIC.get(uri), kind: 0, sec: 0, who: "" };
  if (CLASSIC.has(uri)) return { uri, name: CLASSIC.get(uri), kind: 1, sec: 0, who: "" };
  if (c) return { uri, name: c[0], sec: c[1], kind: c[2], who: c[3] || "" };
  return { uri, name: prettyName(file), sec: 0, kind: dirKind == null ? guessKind(file) : dirKind, who: "" };
};
const soundName = (step) => {
  if (step.uri) return entryOf(step.uri).name;
  if (step.stock) return entryOf(LIB + (D.stock[step.stock] || "")).name || step.stock;
  return "";
};
/* ---------- pictures and more titles: the Home Assistant card's public catalogue, when this browser reaches it ---------- */
// Nothing waits for it: without internet (the Hatch's own Wi-Fi, a house offline) the page is as it is without it.
// Its titles are kept in this browser for the next time; its pictures are shown only once it has been reached this
// time. A picture is art/<file name>.jpg; the catalogue's "no_art" names the files that have none.
const CDN = "https://cdn.jsdelivr.net/gh/redi2001/hatch-rest-card@main/", CAT_KEY = "hatch-cat";
let CAT = null, artOk = false;
const STOCK_FILES = new Set(D.basics.concat(D.classics).map(([, p]) => p).concat(Object.values(D.stock)).map((p) => p.split("/").pop()));
const takeCat = (j) => {
  if (!j || !j.catalog || typeof j.catalog !== "object") return false;
  CAT = { catalog: j.catalog, noArt: new Set(Array.isArray(j.no_art) ? j.no_art : []) }; entriesCache = []; stems = null;
  return true;
};
function loadCat() {
  const kept = store.get(CAT_KEY);
  if (kept && kept.v === 1) takeCat(kept);
  fetch(CDN + "catalog.json", { credentials: "omit" }).then((r) => (r.ok ? r.json() : null)).then((j) => {
    if (!takeCat(j)) return;
    artOk = true; store.set(CAT_KEY, { v: 1, at: Date.now(), catalog: j.catalog, no_art: j.no_art || [] }); render();
  }).catch(() => {});
}
// The picture for a sound on the card, or "" (no catalogue reached, a recording, a file without one).
const picOf = (uri) => {
  if (!artOk || !uri || isRec(uri)) return "";
  const file = decodeURIComponent(uri.split("/").pop() || "");
  return (CAT.catalog[file] || STOCK_FILES.has(file)) && !CAT.noArt.has(file) ? `${CDN}art/${encodeURIComponent(file)}.jpg` : "";
};
const picImg = (uri) => { const u = picOf(uri); return u ? `<img class="pic" src="${esc(u)}" alt="" loading="lazy" decoding="async" onload="this.classList.add('in')" onerror="this.hidden=true">` : ""; };
// A file's title from its name without the ending, as the Hatch's Recent names what it played.
let stems = null;
const stemTitle = (stem) => {
  if (!stems) { stems = new Map(); for (const f of Object.keys(CAT ? CAT.catalog : {}).concat(Object.keys(D.catalog))) stems.set(f.replace(/\.[a-z0-9]+$/i, ""), f); }
  const f = stems.get(stem);
  if (f) return entryOf(LIB + "/" + f).name;
  const p = D.basics.concat(D.classics).find(([, x]) => x.split("/").pop().replace(/\.[a-z0-9]+$/i, "") === stem);
  return p ? p[0] : stem;
};

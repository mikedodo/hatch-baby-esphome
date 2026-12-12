/* ---------- the card's sound list ---------- */
const filesKey = () => `hatch-files:${S.s ? S.s.name : ""}`;
async function readFiles(force) {
  if (S.reading) return;
  if (!force) { const c = store.get(filesKey()); if (c && c.v === 2 && Array.isArray(c.files) && c.files.length) { S.files = c.files; render(); return; } }
  S.reading = true; render();
  try {
    const files = [];
    for (const [dir, kind] of D.dirs) {
      for (let offset = 0, guard = 0; guard < 60; guard++) {
        const p = await get(`/api/library?dir=${encodeURIComponent(dir)}&offset=${offset}`).catch(() => null);
        if (!p) break;
        for (const e of p.entries) if (!e.d && !SKIP.test(e.n)) files.push([e.u, kind]);
        if (!p.more || p.next <= offset) break;
        offset = p.next;
      }
    }
    S.files = files; if (files.length) store.set(filesKey(), { v: 2, files });
  } catch (e) { say("Couldn't read the sound list"); }
  S.reading = false; render();
}
// The recordings are read each time the sounds are opened (one short list, and it changes here).
async function readRecs() {
  const recs = [];
  for (let offset = 0, guard = 0; guard < 20; guard++) {
    const p = await get(`/api/library?dir=${encodeURIComponent(REC_DIR)}&offset=${offset}`).catch(() => null);
    if (!p) return;
    for (const e of p.entries) if (!e.d) recs.push(e.u);
    if (!p.more || p.next <= offset) break;
    offset = p.next;
  }
  S.recs = recs; render();
}
const openSounds = () => { if (!S.files) readFiles(false); readRecs(); };
// One file from this phone onto the Hatch's card: what the Hatch plays goes the bytes as they are, anything
// else the browser can decode goes as a WAV file made here (wav.js).
let recInput = null;
function chooseRec() {
  if (S.up) return;
  if (!recInput) {
    recInput = document.createElement("input");
    recInput.type = "file"; recInput.hidden = true; recInput.id = "recfile";
    recInput.addEventListener("change", () => { const f = recInput.files[0]; recInput.value = ""; if (f) upload(f); });
    document.body.appendChild(recInput);
  }
  // Any sound is offered; the kinds the Hatch takes as they are and a voice memo's are named as well, for a
  // chooser that goes by a file's ending.
  const types = (limits().upload || {}).types || [];
  recInput.accept = ["audio/*", "video/*"].concat(types.concat("m4a").map((t) => `.${t}`)).join(",");
  recInput.click();
}
// The sound in a file, decoded by the browser. Decoding in a context that runs at the WAV file's rate gives the
// samples at that rate already; a browser that will not make one decodes at its own rate (resampled in toWav).
async function decodeSound(bytes) {
  const Off = window.OfflineAudioContext || window.webkitOfflineAudioContext, Live = window.AudioContext || window.webkitAudioContext;
  let ctx = null, live = false;
  try { ctx = new Off(1, 1, WAV.rate); } catch (e) { ctx = new Live(); live = true; }
  // (Older Safari answers through the two functions and returns nothing; the others return a promise as well.)
  try { return await new Promise((ok, no) => { const p = ctx.decodeAudioData(bytes, ok, no); if (p && p.then) p.then(ok, no); }); }
  finally { if (live && ctx.close) Promise.resolve(ctx.close()).catch(() => {}); }
}
// A file the Hatch cannot play, as a WAV file it can. Throws what to say when that cannot be done.
async function toWav(file, maxBytes) {
  let sound = null;
  try { sound = await decodeSound(await file.arrayBuffer()); } catch (e) { sound = null; }
  if (!sound || !sound.length) throw new Error("Couldn't read this recording");
  if (wavTooLong(sound.duration, maxBytes)) throw new Error(`Too long: keep it under ${wavMinutes(maxBytes)} minutes`);
  try {
    if (sound.sampleRate !== WAV.rate) {
      const off = new (window.OfflineAudioContext || window.webkitOfflineAudioContext)(1, Math.ceil(sound.duration * WAV.rate), WAV.rate), src = off.createBufferSource();
      src.buffer = sound; src.connect(off.destination); src.start(0);
      sound = await new Promise((ok, no) => { off.oncomplete = (e) => ok(e.renderedBuffer); const p = off.startRendering(); if (p && p.then) p.then(ok, no); });
    }
    const channels = [];
    for (let c = 0; c < sound.numberOfChannels; c++) channels.push(sound.getChannelData(c));
    return new Blob([wavFile(mixMono(channels))], { type: "audio/wav" });
  } catch (e) { throw new Error("Couldn't read this recording"); }
}
// A recording made here: only where the browser lets a page have the microphone (a page served securely; the
// Hatch's own address usually is not, and then nothing of this is shown).
const canRecord = () => !!(window.isSecureContext && navigator.mediaDevices && navigator.mediaDevices.getUserMedia && (window.AudioContext || window.webkitAudioContext) && limits().upload);
let rec = null;
// The microphone's samples as they come, through a sound context: no codec is involved. A context at the WAV
// file's rate gives them at that rate; where the browser will not run one, at its own (converted when sent).
// It stops by itself at the longest recording the Hatch takes.
async function startRec() {
  if (S.up || S.rec || rec || !canRecord()) return;
  const Live = window.AudioContext || window.webkitAudioContext, minutes = wavMinutes(limits().upload.max_bytes);
  const quit = (r) => { clearInterval(r.timer); for (const n of [r.src, r.tap, r.quiet]) try { n && n.disconnect(); } catch (e) { /* not connected */ } if (r.stream) r.stream.getTracks().forEach((t) => t.stop()); if (r.ctx && r.ctx.close) Promise.resolve(r.ctx.close()).catch(() => {}); };
  const wire = (r, ctx) => {
    r.ctx = ctx; r.rate = ctx.sampleRate; r.most = minutes * 60 * r.rate;
    r.src = ctx.createMediaStreamSource(r.stream); r.tap = ctx.createScriptProcessor(4096, 1, 1); r.quiet = ctx.createGain(); r.quiet.gain.value = 0;
    r.tap.onaudioprocess = (e) => { if (rec !== r) return; r.have = takeChunk(r.chunks, r.have, e.inputBuffer.getChannelData(0), r.most); if (r.have >= r.most) stopRec(); };
    // (The pieces only come while the sound goes somewhere: to the speaker, at no volume.)
    r.src.connect(r.tap); r.tap.connect(r.quiet); r.quiet.connect(ctx.destination);
  };
  const r = rec = { chunks: [], have: 0, quit };
  // (The context is made at the tap itself: a phone lets a page start sound only then.)
  let ctx = null;
  try { ctx = new Live({ sampleRate: WAV.rate }); } catch (e) { ctx = new Live(); }
  r.ctx = ctx;
  try { r.stream = await navigator.mediaDevices.getUserMedia({ audio: true }); }
  catch (e) { rec = null; quit(r); return say(e && (e.name === "NotAllowedError" || e.name === "SecurityError") ? "Microphone not allowed" : "Couldn't record"); }
  try {
    try { wire(r, ctx); } catch (e) { quit({ ctx }); wire(r, new Live()); }   // a browser that will not take the microphone at that rate
    if (r.ctx.resume) await r.ctx.resume();
  } catch (e) { rec = null; quit(r); return say("Couldn't record"); }
  S.rec = { sec: 0 }; S.kind = REC; S.q = "";
  r.timer = setInterval(() => { const sec = Math.floor(r.have / r.rate); if (S.rec && S.rec.sec !== sec) { S.rec.sec = sec; render(); } }, 250);
  render();
}
// Stop: the microphone is let go, a name is asked for, and what was recorded goes up like a file.
async function stopRec() {
  const r = rec;
  if (!r || !S.rec) return;
  rec = null; S.rec = null; r.quit(r); render();
  if (!r.have) return say("Couldn't record");
  const title = await ask({ title: "Name this recording", input: recTitle(new Date()), ok: "Add" });
  if (!title || !title.trim()) return;
  upload(new Blob([wavFile(joinChunks(r.chunks), r.rate)], { type: "audio/wav" }), `${title.trim()}.wav`, r.rate !== WAV.rate);
}
document.addEventListener("visibilitychange", () => { if (document.hidden) stopRec(); });
// `name`, `convert`: for a recording made here (a file has its own name, and is converted when it has to be).
async function upload(file, name = file.name, convert = false) {
  if (S.up) return;
  // What the Hatch takes is checked here first, to say so before the file is sent (the Hatch checks it again).
  const lim = limits().upload;
  let body = file;
  if (lim) {
    if (file.size > lim.max_bytes) return say(`That file is larger than ${Math.round(lim.max_bytes / 1048576)} MB`);
    const head = new Uint8Array(await file.slice(0, 12).arrayBuffer().catch(() => new ArrayBuffer(0)));
    if (convert || !recAsIs(name, head, lim.types)) {
      if (!lim.types.includes("wav")) return say(lim.formats);
      name = wavName(name);
      S.up = { name: name.replace(/\.wav$/, ""), converting: true }; S.kind = REC; S.q = ""; render();
      try { body = await toWav(file, lim.max_bytes); } catch (e) { S.up = null; render(); return say(e.message); }
    }
  }
  S.up = { name: name.replace(/\.[a-z0-9]+$/i, ""), pct: 0 }; S.kind = REC; S.q = ""; render();
  const x = new XMLHttpRequest(), done = (msg) => { S.up = null; say(msg); readRecs(); poll(); };
  x.open("POST", `/api/upload?name=${encodeURIComponent(name)}`);
  x.setRequestHeader("Content-Type", "application/octet-stream");
  x.upload.onprogress = (e) => { if (S.up && e.lengthComputable) { S.up.pct = Math.min(99, Math.floor((100 * e.loaded) / e.total)); render(); } };
  x.onload = () => { let j = {}; try { j = JSON.parse(x.responseText); } catch (e) { /* not ours */ } done(x.status === 200 && j.ok ? "Recording added" : j.error || "The Hatch said no"); };
  x.onerror = x.onabort = x.ontimeout = () => done("Can't reach the Hatch");
  x.send(body);
}
let entriesFor = null, recsFor = null, entriesCache = [];
function entries() {
  if (entriesFor === S.files && recsFor === S.recs && entriesCache.length) return entriesCache;
  const onCard = S.files && S.files.length ? new Set(S.files.map(([u]) => u)) : null;
  const basics = D.basics.filter(([, p]) => !onCard || !D.dirs.some(([d]) => p.startsWith(d + "/")) || onCard.has(LIB + p)).map(([, p]) => entryOf(LIB + p));
  const seen = new Set(basics.map((b) => b.uri));
  const rest = D.classics.map(([, p]) => entryOf(LIB + p));
  for (const [uri, kind] of S.files || []) if (!seen.has(uri) && !CLASSIC.has(uri) && !HIDE.has(uri)) { seen.add(uri); rest.push(entryOf(uri, kind)); }
  for (const uri of S.recs || []) if (!seen.has(uri)) { seen.add(uri); rest.push(entryOf(uri)); }
  rest.sort((a, b) => a.name.localeCompare(b.name, undefined, { sensitivity: "base" }));
  entriesFor = S.files; recsFor = S.recs; entriesCache = basics.concat(rest);
  return entriesCache;
}
/* ---------- the favorites the Hatch app left on the card, offered for the touch ring ---------- */
// S.stock: null (not asked), { busy }, { none }, { error }, or { items: [stockItem() + added] } in the ring's old order.
async function stockLoad() {
  if (S.stock && S.stock.busy) return;
  S.stock = { busy: true }; render();
  try {
    if (!S.files) await readFiles(false);   // the names of the card's files: each sound is found by its file's name
    const r = await fetch("/api/stock", { cache: "no-store" });
    if (r.status === 404) S.stock = { none: true };
    else if (!r.ok) throw new Error("The Hatch said no");
    else {
      const read = stockRead(new Uint8Array(await r.arrayBuffer())), byFile = new Map();
      for (const uri of entries().map((x) => x.uri).concat((S.files || []).map(([u]) => u))) { const f = decodeURIComponent(uri.split("/").pop() || "").toLowerCase(); if (f && !byFile.has(f)) byFile.set(f, uri); }
      const named = (step) => (step.uri ? entryOf(step.uri).name : step.rainbow ? "Rainbow" : `${(D.colors.find(([, c]) => same(c, step.rgbw)) || ["Light"])[0]}${D.colors.some(([, c]) => same(c, step.rgbw)) ? " light" : ""}`).slice(0, 24);
      S.stock = { items: stockInRingOrder(read).map((x) => stockItem(x, (file) => byFile.get(file.toLowerCase()) || "", named)).filter(Boolean) };
      if (!S.stock.items.length) S.stock = { none: true };
    }
  } catch (e) { S.stock = { error: e && e.message ? e.message : "They could not be read" }; }
  render();
}
// One of them (or, with -1, every one not added yet) onto the end of the touch ring. The Hatch says why not (a full ring).
async function stockAdd(i) {
  const list = !S.stock || !S.stock.items ? [] : i < 0 ? S.stock.items.filter((x) => !x.added) : [S.stock.items[i]].filter(Boolean);
  for (const it of list) {
    if (it.added) continue;
    if (!(await act("ring_save", { name: it.name, step: it.step, plan: it.plan }))) break;
    it.added = true;
  }
  render();
}
const stockLines = () => {
  const k = S.stock;
  const state = !k ? "Not read yet" : k.busy ? "Reading…" : k.none ? "None on this Hatch" : k.error ? esc(k.error) : `${k.items.length} found`;
  const rows = !k || !k.items ? "" : k.items.map((it, i) => `<div class="line"><span class="two">${esc(it.name)}<small>${stepText(it.step)}${it.plan.extra.length ? ` · ${it.plan.extra.length + 1} steps` : ""}${it.more ? ` · ${it.more} more left out` : ""}${it.missing.length ? ` · not on the card: ${esc(it.missing.join(", "))}` : ""}</small></span>
      <button class="small ${it.added ? "" : "on"}" data-a="stock-add" data-v="${i}" ${it.added ? "disabled" : ""}>${it.added ? "Added" : "Add"}</button></div>`).join("")
    + (k.items.filter((x) => !x.added).length > 1 ? '<button class="ghost wide" data-a="stock-add" data-v="-1">Add all to the touch ring</button>' : "");
  return `<div class="line"><span class="two">Hatch app favorites<small>${state}</small></span><button class="small" data-a="stock-read" ${k && k.busy ? "disabled" : ""}>Read</button></div>${rows}`;
};

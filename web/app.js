/* FileSolver console: drives web/server.py, which runs filesolver.exe. */
"use strict";

// ------------------------------------------------------------------ pixel icons
// 9x9 bitmaps, drawn as crisp SVG rects in currentColor.
const ICONS = {
  logo:   ["###......", "#..######", "#.......#", "#...#...#", "#...#...#", "#.#####.#", "#..###..#", "#...#...#", "#########"],
  eye:    [".........", "..#####..", ".#.....#.", "#...#...#", "#..###..#", "#...#...#", ".#.....#.", "..#####..", "........."],
  sort:   ["....#....", "....#....", "..#####..", "...###...", "###.#.###", "#.......#", "#.......#", "#.......#", "#########"],
  signal: [".........", ".#.....#.", "#..#.#..#", "#.#...#.#", "#.#.#.#.#", "#..#.#..#", ".#..#..#.", "....#....", "...###..."],
  log:    ["#########", "#.......#", "#.#####.#", "#.......#", "#.###...#", "#.......#", "#.####..#", "#.......#", "#########"],
  lens:   ["..####...", ".#....#..", "#......#.", "#......#.", "#......#.", ".#....#..", "..#####..", "......##.", ".......##"],
  bars:   [".........", "......##.", "......##.", "...##.##.", "...##.##.", "##.##.##.", "##.##.##.", "##.##.##.", "#########"],
  tree:   ["###......", "#........", "#.###....", "#........", "#.###....", "#...#....", "#...###..", "#........", "#.###...."],
  inbox:  ["#########", "#.......#", "#..###..#", "#.#...#.#", "#....#..#", "#...#...#", "#.......#", "#...#...#", "#########"],
  check:  [".........", "........#", ".......##", "#.....##.", "##...##..", ".##.##...", "..###....", "...#.....", "........."],
  cross:  ["#.......#", "##.....##", ".##...##.", "..##.##..", "...###...", "..##.##..", ".##...##.", "##.....##", "#.......#"],
  book:   ["########.", "#......##", "#.####.##", "#......##", "#.####.##", "#......##", "#.###..##", "#......##", "########."],
  undo:   ["...#.....", "..##.....", ".#######.", "..##....#", "...#....#", "........#", ".......#.", "..#####..", "........."],
  pencil: ["......##.", ".....#..#", "....#..#.", "...#..#..", "..#..#...", ".#..#....", "#..#.....", "##.......", "###......"],
  pin:    [".#######.", ".#.....#.", ".#.###.#.", ".#.....#.", ".#.###.#.", ".#.....#.", ".#..#..#.", ".#.#.#.#.", ".##...##."],
  trash:  ["...###...", "#########", ".#.....#.", ".#.#.#.#.", ".#.#.#.#.", ".#.#.#.#.", ".#.#.#.#.", ".#.....#.", "..#####.."],
  power:  ["....#....", ".#..#..#.", "#...#...#", "#...#...#", "#.......#", "#.......#", ".#.....#.", "..#####..", "........."],
  play:   [".#.......", ".##......", ".###.....", ".####....", ".#####...", ".####....", ".###.....", ".##......", ".#......."],
  stop:   [".........", ".#######.", ".#######.", ".#######.", ".#######.", ".#######.", ".#######.", ".#######.", "........."],
  warn:   ["....#....", "...###...", "...#.#...", "..##.##..", "..##.##..", ".###.###.", ".#######.", "####.####", "#########"],
};

function icon(name, size = 18) {
  const rows = ICONS[name] || ICONS.logo;
  let d = "";
  rows.forEach((row, y) => {
    for (let x = 0; x < row.length; ) {
      if (row[x] !== "#") { x++; continue; }
      let n = 0;
      while (row[x + n] === "#") n++;
      d += `M${x} ${y}h${n}v1h-${n}z`;
      x += n;
    }
  });
  return `<svg class="px" viewBox="0 0 9 9" width="${size}" height="${size}" aria-hidden="true"><path fill="currentColor" d="${d}"/></svg>`;
}

// ------------------------------------------------------------------ commands
const F = {
  rescan: { key: "rescan", type: "check", label: "--rescan: uită verdictele „keep” de dinainte" },
  file:   { key: "file", type: "file", label: "Fișier", required: true, wide: true, placeholder: "alege din Downloads sau scrie o cale", hint: "Ultimele fișiere din Downloads apar când scrii." },
  dir:    { key: "dir", type: "text", label: "Folder deja sortat", required: true, wide: true, placeholder: "C:\\...\\facultate" },
  to:     { key: "to", type: "subject", label: "La materia (--to)", placeholder: "AF, Robotica, AN 2\\..." },
  toReq:  { key: "to", type: "subject", label: "La materia (--to)", required: true, placeholder: "AF, Robotica, AN 2\\..." },
  reason: { key: "reason", type: "text", label: "Motiv (--reason)", placeholder: "opțional" },
};
const idField = (src, extra = {}) => ({ key: "id", type: "id", label: "ID", required: true, placeholder: "8 cifre hex", src, ...extra });

const COMMANDS = [
  { id: "dryrun", group: "SORTARE", label: "Previzualizare", flag: "--dry-run", icon: "eye", fkey: "F2",
    desc: "Arată tot ce s-ar muta și ce ar ajunge la review. Nu atinge niciun fișier.", fields: [F.rescan] },
  { id: "once", group: "SORTARE", label: "Sortează acum", flag: "--once", icon: "sort", moves: true,
    desc: "Sortează ce e acum în Downloads, apoi se oprește. Fiecare mutare intră în jurnal și se poate anula.", fields: [F.rescan],
    warn: "Fișierele din Downloads vor fi mutate în folderele materiilor. Rulează întâi Previzualizarea dacă nu ești sigur." },
  { id: "watch", group: "SORTARE", label: "Pornește watcher", flag: "(fără flag)", icon: "signal", moves: true,
    desc: "Urmărește Downloads și sortează fișierele noi cât timp e pornit. Dacă watcher-ul din fundal rulează deja, ăsta se oprește singur: folosește Jurnal live.",
    warn: "Watcher-ul mută fișierele noi din Downloads până îl oprești." },
  { id: "log", group: "MONITOR", label: "Jurnal live", flag: "filesolver.log", icon: "log", fkey: "F6", local: true,
    desc: "Urmărește în timp real ce face watcher-ul din fundal (filesolverw.exe), linie cu linie." },
  { id: "explain", group: "INSPECTIE", label: "Explică un fișier", flag: "--explain", icon: "lens",
    desc: "Cuvinte-cheie găsite, verdictul, categoria de Desktop și candidații semantici pentru un singur fișier. Nu mută nimic.", fields: [F.file] },
  { id: "evaluate", group: "INSPECTIE", label: "Evaluează acuratețea", flag: "--evaluate", icon: "bars",
    desc: "Clasifică fișierele deja sortate dintr-un folder și raportează acuratețea pe fiecare materie. Nu mută nimic.", fields: [F.dir] },
  { id: "scan", group: "INSPECTIE", label: "Scanează arborele", flag: "--scan", icon: "tree", fkey: "F3",
    desc: "Anii, semestrele și materiile găsite în folderul facultății, plus profilele semantice (le reconstruiește)." },
  { id: "review", group: "REVIEW", label: "Coada de review", flag: "--review", icon: "inbox", fkey: "F4",
    desc: "Sugestii care așteaptă decizia ta. Lângă fiecare apar butoane: acceptă, mută în altă parte sau respinge." },
  { id: "accept", group: "REVIEW", label: "Acceptă sugestia", flag: "--accept", icon: "check", moves: true,
    desc: "Mută fișierul sugerat. Cu --to îl trimiți la altă materie, iar alegerea devine corectură.", fields: [idField("review"), F.to, F.reason],
    warn: "Fișierul din sugestie va fi mutat." },
  { id: "reject", group: "REVIEW", label: "Respinge sugestia", flag: "--reject", icon: "cross", moves: true,
    desc: "Închide sugestia. Fișierul rămâne unde e.", fields: [idField("review"), F.reason],
    warn: "Sugestia va fi închisă (fișierul nu se mută)." },
  { id: "journal", group: "ISTORIC", label: "Jurnalul mutărilor", flag: "--journal", icon: "book", fkey: "F7",
    desc: "Ultimele mutări, cu ID. Fiecare mutare are lângă ea un buton de anulare." },
  { id: "undo", group: "ISTORIC", label: "Anulează o mutare", flag: "--undo", icon: "undo", moves: true,
    desc: "Pune fișierul înapoi (doar dacă e neschimbat; nu suprascrie nimic). „last” = ultima mutare.",
    fields: [idField("journal", { label: "ID sau last", placeholder: "last", last: true })],
    warn: "Fișierul se întoarce de unde a fost mutat." },
  { id: "correct", group: "CORECTURI", label: "Corectează un fișier", flag: "--correct", icon: "pencil", moves: true,
    desc: "Spune-i unde aparține de fapt un fișier. Se ține minte, iar fișierul e mutat acolo dacă e în Downloads sau în folderul facultății.",
    fields: [F.file, F.toReq, F.reason], warn: "Corectura se ține minte și fișierul e mutat la materia aleasă." },
  { id: "corrections", group: "CORECTURI", label: "Corecturi salvate", flag: "--corrections", icon: "pin",
    desc: "Corecturile pe care FileSolver le ține minte." },
  { id: "forget", group: "CORECTURI", label: "Uită o corectură", flag: "--forget", icon: "trash", moves: true,
    desc: "Șterge o corectură salvată.", fields: [idField("corrections")], warn: "Corectura va fi ștearsă." },
  { id: "install", group: "PORNIRE", label: "Pornește la login", flag: "--install", icon: "power", moves: true,
    desc: "Adaugă filesolverw.exe la pornirea Windows.", warn: "Se adaugă o intrare de autostart în registry (HKCU\\...\\Run)." },
  { id: "uninstall", group: "PORNIRE", label: "Scoate de la login", flag: "--uninstall", icon: "power", moves: true,
    desc: "Scoate intrarea de autostart.", warn: "Intrarea de autostart va fi ștearsă." },
];
const CMD = Object.fromEntries(COMMANDS.map((c) => [c.id, c]));

// ------------------------------------------------------------------ helpers
const $ = (s, r = document) => r.querySelector(s);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;", "'": "&#39;" }[c]));
const deburr = (s) => String(s).normalize("NFD").replace(/[\u0300-\u036f]/g, "");
const fold = (s) => String(s).normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase();
const quote = (s) => (/[\s"]/.test(s) || s === "" ? `"${s.replace(/"/g, '\\"')}"` : s);
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const pad2 = (n) => String(n).padStart(2, "0");
const fmtTime = (ms) => { const s = Math.floor(ms / 1000); return `${pad2(Math.floor(s / 60))}:${pad2(s % 60)}`; };
const fmtSize = (b) => (b < 1024 ? `${b} B` : b < 1048576 ? `${(b / 1024).toFixed(0)} KB` : `${(b / 1048576).toFixed(1)} MB`);

async function api(path, body) {
  const opt = { headers: { "X-FileSolver": "1" } };
  if (body !== undefined) {
    opt.method = "POST";
    opt.headers["Content-Type"] = "application/json";
    opt.body = JSON.stringify(body);
  }
  const r = await fetch(path, opt);
  const data = await r.json().catch(() => ({}));
  if (!r.ok) throw new Error(data.error || `HTTP ${r.status}`);
  return data;
}

function cliArgs(cmd, a = {}) {
  const v = (k) => (a[k] || "").trim();
  const opt = (flag, k) => (v(k) ? [flag, v(k)] : []);
  switch (cmd) {
    case "dryrun": return ["--dry-run", ...(a.rescan ? ["--rescan"] : [])];
    case "once": return ["--once", ...(a.rescan ? ["--rescan"] : [])];
    case "watch": return [];
    case "log": return null;
    case "explain": return ["--explain", v("file")];
    case "evaluate": return ["--evaluate", v("dir")];
    case "accept": return ["--accept", v("id"), ...opt("--to", "to"), ...opt("--reason", "reason")];
    case "reject": return ["--reject", v("id"), ...opt("--reason", "reason")];
    case "undo": return ["--undo", v("id")];
    case "correct": return ["--correct", v("file"), "--to", v("to"), ...opt("--reason", "reason")];
    case "forget": return ["--forget", v("id")];
    default: return ["--" + cmd];
  }
}
const cmdline = (cmd, a) => {
  const args = cliArgs(cmd, a);
  return args === null ? "type %LOCALAPPDATA%\\FileSolver\\filesolver.log /follow" : ["filesolver", ...args.map((x) => (x ? quote(x) : "<?>"))].join(" ");
};

// ------------------------------------------------------------------ state
const store = {
  get(k, d) { try { const v = localStorage.getItem(k); return v === null ? d : v; } catch { return d; } },
  set(k, v) { try { localStorage.setItem(k, v); } catch { /* storage blocked: keep going */ } },
};
function loadHistory() {
  try {
    const h = JSON.parse(store.get("fs.history", "[]"));
    return Array.isArray(h) ? h.filter((x) => typeof x === "string").slice(0, 50) : [];
  } catch { return []; }
}
function hydrateIcons() {
  document.querySelectorAll("[data-icon]").forEach((el) => { el.innerHTML = icon(el.dataset.icon, 18); });
}

const S = {
  info: null,
  files: null,
  sel: "dryrun",
  values: {},                // per command: {key: value}
  running: null,             // {cmd, args, started, runId?, abort?}
  runNo: 0,
  filter: new Set(),
  tally: {},
  known: { review: [], journal: [], corrections: [] },
  history: loadHistory(),
  histPos: -1,
};

// ------------------------------------------------------------------ menu + panel
function buildMenu() {
  const menu = $("#menu");
  let group = "";
  let html = "";
  for (const c of COMMANDS) {
    if (c.group !== group) { group = c.group; html += `<div class="menu-group" role="presentation">${group}</div>`; }
    html += `<button class="menu-item" type="button" data-cmd="${c.id}" title="${esc(c.flag)}">${icon(c.icon)}<span>${esc(c.label)}</span>` +
      (c.moves ? `<i class="mv" aria-hidden="true" title="Schimbă fișiere sau setări"></i><span class="sr-only">(schimbă fișiere sau setări)</span>` : "") +
      `</button>`;
  }
  menu.innerHTML = html;
  menu.addEventListener("click", (e) => {
    const b = e.target.closest(".menu-item");
    if (!b) return;
    select(b.dataset.cmd, {}, { focus: "first" });
    if (matchMedia("(max-width: 820px)").matches) $(".panel").scrollIntoView({ block: "start" });
  });
  menu.addEventListener("keydown", (e) => {
    if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
    const items = [...menu.querySelectorAll(".menu-item")];
    const i = items.indexOf(document.activeElement);
    if (i < 0) return;
    e.preventDefault();
    const n = items[(i + (e.key === "ArrowDown" ? 1 : -1) + items.length) % items.length];
    n.focus();
    select(n.dataset.cmd);
  });
}

function select(cmd, prefill = {}, { focus, replace = false } = {}) {
  S.sel = cmd;
  if (location.protocol !== "file:") history.replaceState(null, "", "#" + cmd);
  S.values[cmd] = replace ? { ...prefill } : { ...(S.values[cmd] || {}), ...prefill };
  const c = CMD[cmd];
  document.querySelectorAll(".menu-item").forEach((b) => b.setAttribute("aria-current", String(b.dataset.cmd === cmd)));
  $("#panelIcon").innerHTML = icon(c.icon, 45);
  $("#panelTitle").textContent = deburr(c.label).toUpperCase();
  $("#panelDesc").textContent = c.desc;
  $("#panelBadge").hidden = !c.moves;
  $("#panelBadge").textContent = cmd === "install" || cmd === "uninstall" ? "SCHIMBA SETARI" : "SCHIMBA FISIERE";
  renderForm(c);
  updatePreview();
  updateButtons();
  if (focus) {
    const target = focus === "first" ? $("#form .input, #form input") : $(`#f-${focus}`);
    (target || $("#runBtn")).focus({ preventScroll: true });
  }
}

function renderForm(c) {
  const form = $("#form");
  const vals = S.values[c.id];
  form.innerHTML = (c.fields || []).map((f) => {
    const id = `f-${f.key}`;
    const val = vals[f.key];
    if (f.type === "check") {
      return `<div class="field wide"><label class="check" for="${id}"><input type="checkbox" id="${id}" data-key="${f.key}" ${val ? "checked" : ""}>` +
        `<span class="box" aria-hidden="true"></span><span>${esc(f.label)}</span></label></div>`;
    }
    return `<div class="field ${f.wide ? "wide" : ""}">` +
      `<label for="${id}">${esc(deburr(f.label).toUpperCase())}${f.required ? ' <span class="req" aria-hidden="true">*</span>' : ""}</label>` +
      `<input class="input" id="${id}" data-key="${f.key}" data-type="${f.type}" ${f.required ? "required" : ""} ` +
      `aria-describedby="${id}-hint" placeholder="${esc(f.placeholder || "")}" value="${esc(val || "")}" spellcheck="false">` +
      `<span class="hint" id="${id}-hint">${esc(f.hint || "")}</span></div>`;
  }).join("");
  form.querySelectorAll("input").forEach((inp) => {
    const f = c.fields.find((x) => x.key === inp.dataset.key);
    inp.addEventListener("input", () => {
      S.values[c.id][f.key] = inp.type === "checkbox" ? inp.checked : inp.value;
      if (inp.getAttribute("aria-invalid")) clearError(inp, f);
      updatePreview();
    });
    if (["file", "subject", "id"].includes(f.type)) attachPicker(inp, f, c);
  });
}

function clearError(inp, f) {
  inp.removeAttribute("aria-invalid");
  const h = $(`#${inp.id}-hint`);
  h.classList.remove("err");
  h.textContent = f.hint || "";
}

function validate(c) {
  let first = null;
  for (const f of c.fields || []) {
    if (f.type === "check") continue;
    const inp = $(`#f-${f.key}`);
    const v = (S.values[c.id][f.key] || "").trim();
    let msg = "";
    if (f.required && !v) msg = "Câmp obligatoriu.";
    else if (f.type === "id" && v && !/^[0-9a-f]{8}$/i.test(v) && !(f.last && v.toLowerCase() === "last"))
      msg = f.last ? "ID-ul are 8 cifre hex (sau scrie last)." : "ID-ul are 8 cifre hex, de ex. 1a2b3c4d.";
    else if (v.startsWith("-")) msg = "Nu poate începe cu „-”.";
    if (inp) {
      const h = $(`#${inp.id}-hint`);
      if (msg) { inp.setAttribute("aria-invalid", "true"); h.textContent = msg; h.classList.add("err"); first ||= inp; }
      else clearError(inp, f);
    }
  }
  if (first) first.focus();
  return !first;
}

function updatePreview() {
  $("#preview").textContent = cmdline(S.sel, S.values[S.sel]);
}

function updateButtons() {
  const busy = !!S.running;
  const run = $("#runBtn");
  run.disabled = busy;
  run.classList.toggle("busy", busy);
  $("#stopBtn").disabled = !busy;
  document.body.classList.toggle("running", busy);
  term.setAttribute("aria-busy", String(busy));
  document.title = busy ? `\u25BA ${CMD[S.running.cmd]?.label || ""} \u00B7 FileSolver` : "FileSolver Console";
  const st = $("#runState");
  if (!busy) { st.dataset.state = "idle"; st.textContent = "IDLE"; }
  else if (S.running.cmd === "log") { st.dataset.state = "live"; st.textContent = "LIVE"; }
  else { st.dataset.state = "run"; st.textContent = "RULEAZA " + (CMD[S.running.cmd]?.flag || ""); }
}

// ------------------------------------------------------------------ picker
function attachPicker(inp, f, c) {
  let box = null, items = [], cur = -1;
  const close = () => { box?.remove(); box = null; cur = -1; inp.setAttribute("aria-expanded", "false"); };
  const choose = (it) => {
    inp.value = it.value;
    S.values[c.id][f.key] = it.value;
    clearError(inp, f);
    updatePreview();
    close();
  };
  const source = async () => {
    if (f.type === "file") {
      if (!S.files) S.files = await api("/api/files").catch(() => ({ files: [] }));
      return S.files.files.map((x) => ({ value: x.path, label: x.name, meta: fmtSize(x.size) }));
    }
    if (f.type === "subject") return (S.info?.subjects || []).map((s) => ({ value: s, label: s, meta: "" }));
    const list = (S.known[f.src] || []).map((k) => ({ value: k.id, label: k.id, meta: k.label }));
    return f.last ? [{ value: "last", label: "last", meta: "ultima mutare" }, ...list] : list;
  };
  const render = async () => {
    const all = await source();
    const q = fold(inp.value);
    items = (q ? all.filter((x) => fold(x.label + " " + x.meta + " " + x.value).includes(q)) : all).slice(0, 60);
    if (!box) {
      box = document.createElement("div");
      box.className = "pick";
      box.id = inp.id + "-pick";
      box.setAttribute("role", "listbox");
      inp.setAttribute("aria-controls", box.id);
      inp.parentElement.appendChild(box);
      box.addEventListener("mousedown", (e) => e.preventDefault());
      box.addEventListener("click", (e) => { const b = e.target.closest("button"); if (b) choose(items[+b.dataset.i]); });
    }
    inp.setAttribute("aria-expanded", "true");
    cur = -1;
    box.innerHTML = items.length
      ? items.map((x, i) => `<button type="button" role="option" tabindex="-1" data-i="${i}"><span>${esc(x.label)}</span><span>${esc(x.meta)}</span></button>`).join("")
      : `<div class="none">${f.type === "id" ? "Rulează întâi " + esc(CMD[f.src]?.label || "") + " ca să apară ID-uri aici." : "Nimic potrivit."}</div>`;
  };
  const move = (d) => {
    if (!box || !items.length) return;
    cur = (cur + d + items.length) % items.length;
    box.querySelectorAll("button").forEach((b, i) => b.setAttribute("aria-selected", String(i === cur)));
    box.children[cur]?.scrollIntoView({ block: "nearest" });
  };
  inp.setAttribute("role", "combobox");
  inp.setAttribute("aria-autocomplete", "list");
  inp.setAttribute("aria-expanded", "false");
  inp.addEventListener("focus", render);
  inp.addEventListener("input", render);
  inp.addEventListener("blur", () => setTimeout(close, 120));
  inp.addEventListener("keydown", (e) => {
    if (e.key === "ArrowDown") { e.preventDefault(); box ? move(1) : render(); }
    else if (e.key === "ArrowUp") { e.preventDefault(); move(-1); }
    else if (e.key === "Enter" && box && cur >= 0) { e.preventDefault(); choose(items[cur]); }
    else if (e.key === "Escape" && box) { e.preventDefault(); e.stopPropagation(); close(); }
  });
}

// ------------------------------------------------------------------ terminal
const term = $("#term");
let follow = true;

const TALLY = [
  { k: "moved", label: "MUTAT" },
  { k: "would", label: "AR MUTA" },
  { k: "review", label: "REVIEW" },
  { k: "keep", label: "RAMANE" },
  { k: "error", label: "ERORI" },
];

function buildTally() {
  $("#tally").innerHTML = TALLY.map((t) =>
    `<button type="button" data-k="${t.k}" aria-pressed="false" title="Arată doar liniile ${t.label}"><b class="tag ${t.k}">${t.label}</b><span class="n" id="n-${t.k}">0</span></button>`).join("");
  $("#tally").addEventListener("click", (e) => {
    const b = e.target.closest("button");
    if (!b) return;
    const k = b.dataset.k;
    S.filter.has(k) ? S.filter.delete(k) : S.filter.add(k);
    b.setAttribute("aria-pressed", String(S.filter.has(k)));
    applyFilter();
  });
}
function resetTally() {
  S.tally = {};
  TALLY.forEach((t) => ($(`#n-${t.k}`).textContent = "0"));
}
function bump(k) {
  const key = k === "warn" ? "error" : k;
  if (!TALLY.some((t) => t.k === key)) return;
  S.tally[key] = (S.tally[key] || 0) + 1;
  $(`#n-${key}`).textContent = S.tally[key];
}
function applyFilter() {
  term.querySelectorAll(".ln").forEach((el) => {
    const k = el.dataset.k === "warn" ? "error" : el.dataset.k;
    el.classList.toggle("hide", S.filter.size > 0 && !S.filter.has(k));
  });
}

const RULES = [
  [/^WOULD\s+review\s/, "review", "WOULD"],
  [/^WOULD\s+/, "would", "WOULD"],
  [/^moved\s/, "moved", "MOVED"],
  [/^(match|known|sem|file)\s/, "match"],
  [/^review\s/, "review", "REVIEW"],
  [/^keep\s/, "keep", "KEEP"],
  [/^(warn|busy|gone)\s/, "warn"],
  [/^(error|config error|move failed|not a file|not a folder)\b/, "error", "ERROR"],
  [/^(ai|watching|semantic:|autostart)\b/, "info"],
  [/^(done:|startup scan:|overall:)/, "sum", null],
];

function decorate(text) {
  let h = esc(text);
  h = h.replace(/ -&gt; (.+?)(?=\s{2}|$)/, ' -&gt; <span class="dest">$1</span>');
  h = h.replace(/(\[[A-Za-z]+=[^\]]*\])$/, '<span class="score">$1</span>');
  h = h.replace(/\b([0-9a-f]{8})\b/g, '<span class="idref">$1</span>');
  return h;
}

function print(raw, ctx = {}) {
  let text = raw;
  let stamp = "";
  const ts = /^\[(\d{4}-\d\d-\d\d \d\d:\d\d:\d\d)\] (.*)$/.exec(text);
  if (ts) { stamp = ts[1].slice(11); text = ts[2]; }

  let k = "plain", tag = null;
  for (const [re, kind, label] of RULES) {
    const m = re.exec(text);
    if (!m) continue;
    k = kind;
    if (kind === "sum") break;
    if (kind === "error" && !/^error\b/.test(text)) { tag = "ERROR"; break; }
    tag = label || m[1].replace(/:$/, "").toUpperCase();
    if (/^WOULD\s/.test(text)) text = text.replace(/^WOULD\s+(review\s+)?/, "");
    else text = text.replace(/^\S+\s*/, "");
    break;
  }
  if (k === "plain" && /^\s{4}\w+:/.test(text)) k = "dim-sub";

  const el = document.createElement("div");
  el.className = "ln " + (k === "dim-sub" ? "" : k);
  el.dataset.k = k;
  let html = "";
  if (stamp) html += `<span class="stamp">${stamp}</span>`;
  if (tag) html += `<span class="tag ${k}">${esc(tag)}</span>`;
  const body = k === "dim-sub"
    ? esc(text).replace(/^(\s+)(\w+:)/, '$1<span class="score">$2</span>')
    : decorate(text);
  el.innerHTML = html + `<span class="tx">${body}</span>`;
  addActions(el, raw, text, k, ctx);
  if (!ctx.nocount) bump(k);
  if (S.filter.size && !S.filter.has(k === "warn" ? "error" : k)) el.classList.add("hide");
  append(el);
}

function sys(label, value) {
  const el = document.createElement("div");
  el.className = "ln sys";
  el.dataset.k = "sys";
  el.innerHTML = `<span class="tx">${label ? `<b>${esc(label.padEnd(11, "."))}</b> ` : ""}${esc(value)}</span>`;
  append(el);
}

function append(el) {
  const cur = term.querySelector(".cursor");
  term.insertBefore(el, cur?.parentElement === term ? cur : null);
  if (term.childElementCount > 6000) for (let i = 0; i < 1000; i++) term.firstElementChild?.remove();
  if (follow) scheduleScroll();
}

let scrollQueued = false;
function scheduleScroll() {
  if (scrollQueued) return;
  scrollQueued = true;
  requestAnimationFrame(() => { scrollQueued = false; term.scrollTop = term.scrollHeight; });
}

function ensureCursor() {
  if (!term.querySelector(".cursor")) {
    const c = document.createElement("span");
    c.className = "cursor";
    term.appendChild(c);
  }
}

// action buttons next to lines that carry an ID or a file name
function addActions(el, raw, text, k, ctx) {
  const acts = [];
  const cmd = ctx.cmd;
  let m;
  if (cmd === "review" && (m = /^\[([0-9a-f]{8})\] (.*)$/.exec(raw))) {
    S.known.review.push({ id: m[1], label: m[2].split(/[\\/]/).pop() });
    acts.push(["ACCEPTA", "ok", () => runCommand("accept", { id: m[1] })]);
    acts.push(["ALTA MATERIE", "alt", () => select("accept", { id: m[1], to: "" }, { focus: "to" })]);
    acts.push(["RESPINGE", "no", () => runCommand("reject", { id: m[1] })]);
  } else if (k === "review" && (m = /\[id ([0-9a-f]{8})\]/.exec(raw))) {
    acts.push(["ACCEPTA", "ok", () => runCommand("accept", { id: m[1] })]);
    acts.push(["RESPINGE", "no", () => runCommand("reject", { id: m[1] })]);
  } else if (cmd === "journal" && (m = /^([0-9a-f]{8})\s/.exec(raw))) {
    const src = (/\s(\S+)\s+->/.exec(raw) || [])[1] || "";
    S.known.journal.push({ id: m[1], label: raw.slice(10, 29) + " " + src.split(/[\\/]/).pop() });
    if (/\sdone\s/.test(raw)) acts.push(["ANULEAZA", "no", () => runCommand("undo", { id: m[1] })]);
  } else if (cmd === "corrections" && (m = /^\[([0-9a-f]{8})\]\s+\S+\s+\S+\s+(.*?):/.exec(raw))) {
    S.known.corrections.push({ id: m[1], label: m[2] });
    acts.push(["UITA", "no", () => runCommand("forget", { id: m[1] })]);
  } else if ((cmd === "dryrun" || cmd === "once" || cmd === "log" || cmd === "watch") &&
             (["keep", "would", "review"].includes(k) || (k === "match" && cmd === "dryrun")) && S.info?.downloads) {
    const name = text.split(/ -> |\s{2}/)[0].trim();
    if (name && !/[\\/]/.test(name)) {
      const path = S.info.downloads.replace(/[\\/]$/, "") + "\\" + name;
      acts.push(["EXPLICA", "", () => runCommand("explain", { file: path })]);
      if (k !== "match") acts.push(["CORECTEAZA", "alt", () => select("correct", { file: path, to: "" }, { focus: "to" })]);
    }
  }
  if (!acts.length) return;
  const wrap = document.createElement("span");
  wrap.className = "ln-acts";
  for (const [label, cls, fn] of acts) {
    const b = document.createElement("button");
    b.type = "button";
    b.className = "act " + cls;
    b.textContent = label;
    b.addEventListener("click", fn);
    wrap.appendChild(b);
  }
  el.querySelector(".tx").appendChild(wrap);
}

function runHead(cmd, line) {
  const n = ++S.runNo;
  const d = new Date();
  const el = document.createElement("div");
  el.className = "run-head";
  el.innerHTML = `<span>#${pad2(n)} ${pad2(d.getHours())}:${pad2(d.getMinutes())}:${pad2(d.getSeconds())}</span><code>${esc(line)}</code>`;
  append(el);
}
function runEnd(code, ms, killed) {
  const el = document.createElement("div");
  const ok = code === 0 && !killed;
  el.className = "run-end " + (killed ? "killed" : ok ? "ok" : "fail");
  el.innerHTML = `<span>${killed ? "OPRIT" : ok ? "GATA" : "COD " + code}</span><small>${fmtTime(ms)} min:s</small>`;
  append(el);
}

// ------------------------------------------------------------------ running
let tick = null;
function startClock(started) {
  clearInterval(tick);
  const f = () => ($("#elapsed").textContent = fmtTime(Date.now() - started));
  f();
  tick = setInterval(f, 500);
}
function stopClock() { clearInterval(tick); }

async function runCommand(cmd, args = {}, { confirmed = false } = {}) {
  const c = CMD[cmd];
  if (!c) return;
  if (S.running) { flash("Altă comandă rulează. Oprește-o întâi (Esc)."); return; }
  select(cmd, args, { replace: true });
  const vals = S.values[cmd];
  if (!validate(c)) return;
  if (c.moves && !confirmed) {
    const ok = await confirmDialog(c, cmdline(cmd, vals));
    if (!ok) return;
  }
  if (cmd === "log") return liveLog();

  S.running = { cmd, started: Date.now() };
  updateButtons();
  resetTally();
  if (cmd === "review") S.known.review = [];
  if (cmd === "journal") S.known.journal = [];
  if (cmd === "corrections") S.known.corrections = [];
  runHead(cmd, cmdline(cmd, vals));
  $("#termTitle").textContent = deburr(c.flag.startsWith("-") ? c.flag : c.label).toUpperCase();
  startClock(S.running.started);
  ensureCursor();
  try {
    const run = await api("/api/run", { cmd, args: vals });
    await attach(run, cmd);
  } catch (e) {
    print("error  " + e.message);
    finish();
  }
}

async function attach(run, cmd) {
  S.running = { ...S.running, cmd, runId: run.id, started: run.started * 1000 };
  updateButtons();
  startClock(S.running.started);
  let got = 0, exited = false, lines = 0, fails = 0;
  const t0 = Date.now();
  while (!exited) {
    try {
      const r = await fetch(`/api/stream?id=${run.id}&from=${got}`, { headers: { "X-FileSolver": "1" } });
      if (!r.ok) throw new Error((await r.json().catch(() => ({}))).error || `HTTP ${r.status}`);
      await readNdjson(r, (ev) => {
        fails = 0;
        if (ev.t === "ping") return;
        got++;
        if (ev.t === "out") { print(ev.d, { cmd }); lines++; }
        else if (ev.t === "exit") {
          exited = true;
          if (cmd === "watch" && lines === 0 && ev.code === 0 && Date.now() - t0 < 4000)
            sys("", "Watcher-ul din fundal rulează deja, așa că ăsta s-a oprit. Vezi ce face cu F6 (Jurnal live).");
          else if (lines === 0) print("(fără ieșire)");
          runEnd(ev.code, ev.ms, S.running?.stopping);
          announce(summaryFor(cmd, ev.code, S.running?.stopping));
        }
      });
      if (!exited) await sleep(500);
    } catch (e) {
      if (++fails > 3) { print("error  conexiunea cu serverul s-a pierdut: " + e.message); break; }
      await sleep(1000);  // the run keeps going server-side: re-attach from the last event
    }
  }
  finish();
  if (["accept", "reject", "undo", "correct", "forget", "once"].includes(cmd)) S.files = null;
}

async function readNdjson(resp, onEvent) {
  const reader = resp.body.getReader();
  const dec = new TextDecoder();
  let buf = "";
  for (;;) {
    const { value, done } = await reader.read();
    if (done) break;
    buf += dec.decode(value, { stream: true });
    let i;
    while ((i = buf.indexOf("\n")) >= 0) {
      const line = buf.slice(0, i);
      buf = buf.slice(i + 1);
      if (line) onEvent(JSON.parse(line));
    }
  }
}

async function liveLog() {
  const ac = new AbortController();
  S.running = { cmd: "log", started: Date.now(), abort: ac };
  updateButtons();
  resetTally();
  runHead("log", cmdline("log"));
  $("#termTitle").textContent = "JURNAL LIVE";
  startClock(S.running.started);
  ensureCursor();
  try {
    const r = await fetch("/api/log?lines=120", { headers: { "X-FileSolver": "1" }, signal: ac.signal });
    await readNdjson(r, (ev) => {
      if (ev.t === "out") print(ev.d, { cmd: "log" });
      else if (ev.t === "mark") sys("", "── " + ev.d + " ──");
      else if (ev.t === "ping" && "watcher" in ev) setWatcher(ev.watcher);
    });
  } catch (e) {
    if (e.name !== "AbortError") print("error  " + e.message);
  }
  runEnd(0, Date.now() - S.running.started, true);
  finish();
}

function finish() {
  S.running = null;
  stopClock();
  updateButtons();
}

async function stop() {
  if (!S.running) return;
  S.running.stopping = true;
  if (S.running.abort) S.running.abort.abort();
  else await api("/api/stop", {}).catch((e) => print("error  " + e.message));
}

// ------------------------------------------------------------------ dialogs
let lastFocus = null;
const BACKGROUND = ["header.menubar", ".desk", "#fkeys"];
function setInert(on) { BACKGROUND.forEach((sel) => { const el = $(sel); if (el) el.inert = on; }); }
function openScrim(id, focusSel) {
  lastFocus = document.activeElement;
  setInert(true);
  $(id).hidden = false;
  $(focusSel).focus();
}
function closeScrim(id) {
  $(id).hidden = true;
  setInert(false);
  lastFocus?.focus?.();
}
function confirmDialog(c, line) {
  return new Promise((resolve) => {
    $("#confirmTitle").textContent = deburr(c.label).toUpperCase() + "?";
    $("#confirmBody").textContent = c.warn || "Comanda schimbă fișiere.";
    $("#confirmCmd").textContent = line;
    openScrim("#confirm", "#confirmNo");
    const done = (v) => {
      closeScrim("#confirm");
      $("#confirmYes").onclick = $("#confirmNo").onclick = null;
      $("#confirm").onkeydown = $("#confirm").onmousedown = null;
      resolve(v);
    };
    $("#confirmYes").onclick = () => done(true);
    $("#confirmNo").onclick = () => done(false);
    $("#confirm").onmousedown = (e) => { if (e.target.id === "confirm") done(false); };
    $("#confirm").onkeydown = (e) => {
      if (e.key === "Escape") { e.stopPropagation(); done(false); }
      if (e.key === "Tab") trap(e, "#confirm");
    };
  });
}
function trap(e, id) {
  const f = [...$(id).querySelectorAll("button")];
  const i = f.indexOf(document.activeElement);
  e.preventDefault();
  f[(i + (e.shiftKey ? -1 : 1) + f.length) % f.length].focus();
}
function help() {
  openScrim("#help", "#helpClose");
}
$("#helpClose").onclick = () => closeScrim("#help");
$("#help").addEventListener("mousedown", (e) => { if (e.target.id === "help") closeScrim("#help"); });
$("#help").addEventListener("keydown", (e) => {
  if (e.key === "Escape" || e.key === "F1") { e.preventDefault(); e.stopPropagation(); closeScrim("#help"); }
  if (e.key === "Tab") trap(e, "#help");
});

// Screen readers get one sentence when a run ends, not the whole stream.
function announce(msg) {
  const sr = $("#sr");
  sr.textContent = "";
  setTimeout(() => (sr.textContent = msg), 60);
}
function summaryFor(cmd, code, stopped) {
  const label = CMD[cmd]?.label || cmd;
  const counts = TALLY.filter((t) => S.tally[t.k]).map((t) => `${S.tally[t.k]} ${t.label.toLowerCase()}`).join(", ");
  const state = stopped ? "oprit" : code === 0 ? "gata" : `terminat cu cod ${code}`;
  return `${label}: ${state}${counts ? ". " + counts : ""}`;
}
function flash(msg) { print("warn   " + msg, { nocount: true }); }

// ------------------------------------------------------------------ prompt
const FLAG2CMD = {
  "--dry-run": "dryrun", "--once": "once", "--explain": "explain", "--evaluate": "evaluate", "--scan": "scan",
  "--review": "review", "--accept": "accept", "--reject": "reject", "--journal": "journal", "--undo": "undo",
  "--correct": "correct", "--corrections": "corrections", "--forget": "forget", "--install": "install",
  "--uninstall": "uninstall", "--log": "log", "--watch": "watch",
};
const VALUE_OF = { explain: "file", evaluate: "dir", accept: "id", reject: "id", undo: "id", correct: "file", forget: "id" };

function tokenize(s) {
  const out = [];
  const re = /"((?:\\"|[^"])*)"|(\S+)/g;
  let m;
  while ((m = re.exec(s))) out.push(m[1] !== undefined ? m[1].replace(/\\"/g, '"') : m[2]);
  return out;
}

function parsePrompt(line) {
  const t = tokenize(line.trim());
  if (t[0] && /^filesolver(\.exe)?$/i.test(t[0])) t.shift();
  const word = (t[0] || "").toLowerCase();
  if (["clear", "cls"].includes(word)) return { local: "clear" };
  if (["help", "?", "/?", "--help"].includes(word)) return { local: "help" };
  if (["log", "tail"].includes(word)) return { cmd: "log", args: {} };
  if (["watch", ""].includes(word) && t.length <= 1) return word ? { cmd: "watch", args: {} } : null;
  let cmd = null;
  const args = {};
  for (let i = 0; i < t.length; i++) {
    const tok = t[i];
    if (tok === "--to" || tok === "--reason") { args[tok.slice(2)] = t[++i] ?? ""; continue; }
    if (tok === "--rescan") { args.rescan = true; continue; }
    if (FLAG2CMD[tok] && !cmd) {
      cmd = FLAG2CMD[tok];
      if (VALUE_OF[cmd]) args[VALUE_OF[cmd]] = t[++i] ?? "";
      continue;
    }
    if (tok === "--config") return { error: "--config nu e disponibil aici: serverul folosește subjects.cfg de lângă exe." };
    return { error: `nu înțeleg „${tok}”. Scrie help pentru ajutor.` };
  }
  return cmd ? { cmd, args } : { error: "lipsește comanda. Scrie help pentru ajutor." };
}

function promptSubmit(e) {
  e.preventDefault();
  const inp = $("#cmdline");
  const line = inp.value;
  if (!line.trim()) return;
  S.history = [line, ...S.history.filter((h) => h !== line)].slice(0, 50);
  store.set("fs.history", JSON.stringify(S.history));
  S.histPos = -1;
  inp.value = "";
  const p = parsePrompt(line);
  if (!p) return;
  if (p.local === "clear") return clearTerm();
  if (p.local === "help") return help();
  if (p.error) { print("error  " + p.error); return; }
  runCommand(p.cmd, p.args);
}

function promptKeys(e) {
  const inp = e.target;
  if (e.key === "ArrowUp" || e.key === "ArrowDown") {
    if (!S.history.length) return;
    e.preventDefault();
    S.histPos = Math.max(-1, Math.min(S.history.length - 1, S.histPos + (e.key === "ArrowUp" ? 1 : -1)));
    inp.value = S.histPos < 0 ? "" : S.history[S.histPos];
  } else if (e.key === "Tab") {
    const m = /(\S*)$/.exec(inp.value.slice(0, inp.selectionStart));
    const part = m[1];
    if (!part) return;
    const flags = [...Object.keys(FLAG2CMD), "--to", "--reason", "--rescan"];
    const hits = part.startsWith("-") ? flags.filter((f) => f.startsWith(part))
      : (S.info?.subjects || []).filter((s) => s.toLowerCase().startsWith(part.toLowerCase()));
    if (!hits.length) return;
    e.preventDefault();
    const pick = hits.length === 1 ? hits[0] + " " : commonPrefix(hits);
    inp.value = inp.value.slice(0, inp.selectionStart - part.length) + pick + inp.value.slice(inp.selectionStart);
    if (hits.length > 1 && pick === part) sys("", hits.join("  "));
  }
}
function commonPrefix(a) {
  let p = a[0];
  for (const s of a) while (!s.startsWith(p)) p = p.slice(0, -1);
  return p;
}

function clearTerm() {
  term.innerHTML = "";
  resetTally();
  if (S.running) ensureCursor();
}

// ------------------------------------------------------------------ chrome
const FKEYS = [
  ["F1", "Ajutor", () => help()],
  ["F2", "Preview", () => runCommand("dryrun", S.values.dryrun || {})],
  ["F3", "Scan", () => runCommand("scan")],
  ["F4", "Review", () => runCommand("review")],
  ["F5", "Rulează", () => runSelected()],
  ["F6", "Live", () => runCommand("log")],
  ["F7", "Jurnal", () => runCommand("journal")],
  ["ESC", "Stop", () => stop()],
];
function buildFkeys() {
  const bar = $("#fkeys");
  bar.innerHTML = FKEYS.map(([k, l], i) => `<button class="fkey" type="button" data-i="${i}"><b>${k}</b><span>${l}</span></button>`).join("");
  bar.addEventListener("click", (e) => { const b = e.target.closest(".fkey"); if (b) FKEYS[+b.dataset.i][2](); });
}

function runSelected() { runCommand(S.sel, S.values[S.sel]); }

function setWatcher(on) {
  const w = $("#watcherState");
  w.dataset.state = on ? "on" : "off";
  w.textContent = on ? "WATCHER ACTIV" : "WATCHER OPRIT";
}

function bindGlobal() {
  $("#form").addEventListener("submit", (e) => { e.preventDefault(); runSelected(); });
  $("#stopBtn").addEventListener("click", stop);
  $("#promptForm").addEventListener("submit", promptSubmit);
  $("#cmdline").addEventListener("keydown", promptKeys);
  $("#clearBtn").addEventListener("click", clearTerm);
  $("#copyBtn").addEventListener("click", async () => {
    const txt = [...term.querySelectorAll(".ln:not(.hide), .run-head, .run-end")].map((el) => el.innerText.replace(/\n/g, " ")).join("\n");
    try { await navigator.clipboard.writeText(txt); $("#copyBtn").textContent = "COPIAT!"; }
    catch { $("#copyBtn").textContent = "EROARE"; }
    setTimeout(() => ($("#copyBtn").textContent = "COPIAZA"), 1200);
  });
  const fb = $("#followBtn");
  fb.addEventListener("click", () => {
    follow = !follow;
    fb.setAttribute("aria-pressed", String(follow));
    if (follow) scheduleScroll();
  });
  // Only a gesture of the user may switch auto-follow off: lines appended during a burst
  // also move the "distance to the end" and must not count as the user scrolling away.
  let userMoved = false, userTimer = 0;
  const intent = () => { userMoved = true; clearTimeout(userTimer); userTimer = setTimeout(() => (userMoved = false), 500); };
  ["wheel", "touchmove", "pointerdown", "keydown"].forEach((t) => term.addEventListener(t, intent, { passive: true }));
  const setFollow = (on) => { if (on !== follow) { follow = on; fb.setAttribute("aria-pressed", String(on)); } };
  term.addEventListener("scroll", () => {
    const atEnd = term.scrollHeight - term.scrollTop - term.clientHeight < 30;
    if (atEnd) setFollow(true);
    else if (userMoved) setFollow(false);
  });
  const crt = $("#crtToggle");
  const setCrt = (on) => { document.body.classList.toggle("crt", on); crt.setAttribute("aria-pressed", String(on)); store.set("fs.crt", on ? "1" : "0"); };
  setCrt(store.get("fs.crt", "1") !== "0");
  crt.addEventListener("click", () => setCrt(!document.body.classList.contains("crt")));

  document.addEventListener("keydown", (e) => {
    const modal = !$("#confirm").hidden || !$("#help").hidden;
    if (modal) return;
    const map = { F1: 0, F2: 1, F3: 2, F4: 3, F5: 4, F6: 5, F7: 6 };
    if (e.key in map) { e.preventDefault(); FKEYS[map[e.key]][2](); return; }
    if (e.key === "Enter" && (e.ctrlKey || e.metaKey)) { e.preventDefault(); runSelected(); return; }
    if (e.key === "Escape" && S.running) { e.preventDefault(); stop(); return; }
    if ((e.key === "l" || e.key === "L") && e.ctrlKey) { e.preventDefault(); clearTerm(); }
  });

  const clock = () => { const d = new Date(); $("#clock").textContent = `${pad2(d.getHours())}:${pad2(d.getMinutes())}:${pad2(d.getSeconds())}`; };
  clock();
  setInterval(clock, 1000);
  setInterval(async () => { try { setWatcher((await api("/api/info")).watcher); } catch { /* server gone */ } }, 15000);
}

async function boot() {
  hydrateIcons();
  buildMenu();
  buildTally();
  buildFkeys();
  bindGlobal();
  const wanted = location.hash.slice(1);
  select(CMD[wanted] ? wanted : "dryrun");
  sys("", "FILESOLVER WEB CONSOLE · paleta EGA, 16 culori");
  try {
    const info = (S.info = await api("/api/info"));
    setWatcher(info.watcher);
    sys("EXE", info.exe || "NU E GĂSIT: compilează (cmake --build build) sau setează FILESOLVER_EXE");
    sys("CONFIG", info.config || "-");
    sys("FACULTATE", info.root || "-");
    sys("SEMANTIC", `${info.semantic} · non_academic = ${info.non_academic} · ${info.subjects.length} materii, ${info.categories.length} categorii Desktop`);
    sys("WATCHER", info.watcher ? "activ în fundal (F6 ca să-l urmărești)" : "oprit");
    S.files = await api("/api/files").catch(() => null);
    sys("DOWNLOADS", info.downloads + (S.files ? ` (${S.files.files.length} fișiere)` : ""));
    sys("", "Gata. Alege o comandă din stânga sau scrie una jos. F1 = ajutor.");
    if (info.current) {
      sys("", "O comandă pornită înainte rulează încă; mă reconectez la ea.");
      runHead(info.current.cmd, ["filesolver", ...info.current.args.map(quote)].join(" "));
      ensureCursor();
      attach(info.current, info.current.cmd);
    }
  } catch (e) {
    print("error  serverul nu răspunde: " + e.message);
  }
}

if (location.protocol === "file:") {
  hydrateIcons(); buildMenu(); buildFkeys();
  sys("", "Ai deschis fisierul direct. Comenzile au nevoie de server: ruleaza `python web\\server.py` si deschide http://127.0.0.1:8765/");
} else boot();

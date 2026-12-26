"use strict";
const $ = id => document.getElementById(id);
const post = (op, more = {}) => window.webkit?.messageHandlers.blood.postMessage({ op, ...more });
const editor = $("editor"), paint = $("paint"), reader = $("reader"), tree = $("tree");

const state = { open: "", root: "", pages: [], projects: [], links: [], selected: "", mode: 0, dirty: false, timer: 0, back: [], forward: [], folded: new Set(), asked: null, query: "", saving: false, stuck: false };

// ---- saving ----
function flush(force = false) {
  clearTimeout(state.timer);
  if (!state.open || (!state.dirty && !force)) return;
  state.dirty = false;
  state.saving = true;
  post("save", { page: state.open, text: editor.value, force });
}
function touched() {
  state.dirty = true;
  draw();
  clearTimeout(state.timer);
  state.timer = setTimeout(flush, 500);
}

// ---- moving around ----
function go(page, line = 0, remember = true) {
  if (!page) return;
  flush();
  if (remember && state.open && state.open !== page) { state.back.push(state.open); state.forward = []; }
  post("open", { page, line });
}
function travel(from, to) {
  const page = from.pop();
  if (!page) return;
  if (state.open) to.push(state.open);
  go(page, 0, false);
}

// ---- drawing ----
function highlight(text) {
  let fence = false;
  return text.split("\n").map(line => {
    const safe = escapeHtml(line);
    if (/^\s*(```|~~~)/.test(line)) { fence = !fence; return `<span class="d">${safe}</span>`; }
    if (fence) return `<span class="c">${safe}</span>`;
    if (/^#{1,6} /.test(line)) return safe.replace(/^(#+)(.*)$/, '<span class="m">$1</span><span class="h">$2</span>');
    if (/^\s*>/.test(line)) return `<span class="q">${safe}</span>`;
    return safe
      .replace(/^(\s*(?:[-*+]|\d+\.) (?:\[[ xX]\])?)/, '<span class="m">$1</span>')
      .replace(/\[\[[^\]]+\]\]/g, '<span class="l">$&</span>')
      .replace(/`[^`]+`/g, '<span class="c">$&</span>');
  }).join("\n") + "\n";
}

function resolve(target) {
  const name = target.split(/[|#]/)[0].replace(/\\$/, "").trim().replace(/\.md$/, "");
  if (name.includes("/")) return state.pages.includes(name) ? name : "";
  const own = state.open.split("/")[0] + "/" + name;
  return state.pages.includes(own) ? own : state.pages.find(p => p.split("/")[1] === name) || "";
}
function link(inner) {
  const [target, title] = inner.split("|");
  const found = resolve(target);
  return `<a class="${found ? "" : "missing"}" data-page="${escapeHtml(found)}">${escapeHtml(title || target)}</a>`;
}
// Pictures come only from files inside the notes folder.
function picture(src, alt) {
  if (/^[a-z]+:/i.test(src) || src.startsWith("/") || src.split("/").includes("..")) return escapeHtml(alt);
  const folder = state.open.startsWith("shell/") ? "" : state.open.split("/")[0] + "/";
  const path = (state.root + "/" + folder + src).split("/").map(encodeURIComponent).join("/");
  return `<img src="file://${path}" alt="${escapeHtml(alt)}">`;
}

function draw() {
  paint.innerHTML = highlight(editor.value);
  paint.scrollTop = editor.scrollTop;
  if (state.mode) reader.innerHTML = markdown(editor.value, link, picture);
}

function layout() {
  const has = !!state.open;
  editor.disabled = !has;
  $("writing").hidden = state.mode === 2 && has;
  reader.hidden = !state.mode || !has;
  $("empty").hidden = has;
  $("art").hidden = has && (editor.value !== "" || state.mode !== 0);
  $("view-mode").textContent = ["Edit", "Split", "Read"][state.mode];
  for (const b of $("tools").querySelectorAll("[data-put], [data-wrap], #ask-open")) b.disabled = !has || state.mode === 2;
  editor.placeholder = "";
}

function drawTree() {
  const held = document.activeElement?.dataset?.name;
  const rows = [];
  for (const project of state.projects) {
    const closed = state.folded.has(project);
    rows.push(`<button class="project" data-name="${escapeHtml(project)}" aria-expanded="${!closed}">${closed ? "▸" : "▾"} ${escapeHtml(project)}</button>`);
    if (closed) continue;
    for (const page of state.pages.filter(p => p.split("/")[0] === project))
      rows.push(`<button class="page${page === state.open ? " open" : ""}" data-name="${escapeHtml(page)}" draggable="true">${escapeHtml(page.slice(project.length + 1))}</button>`);
  }
  const html = rows.join("");
  if (tree.dataset.html === html) return;
  tree.dataset.html = html;
  tree.innerHTML = html;
  if (held) tree.querySelector(`[data-name="${CSS.escape(held)}"]`)?.focus();
}

// ---- dialogs ----
function ask(text, { value, ok = "OK", list } = {}) {
  const dialog = $("dialog"), input = $("dialog-input"), box = $("dialog-list");
  if (dialog.open) return Promise.resolve(null);
  $("dialog-text").textContent = text;
  input.hidden = value === undefined;
  input.value = value ?? "";
  $("dialog-ok").textContent = ok;
  $("dialog-ok").hidden = !!list;
  box.replaceChildren(...(list || []).map(([label, run]) => {
    const b = document.createElement("button");
    b.type = "button";
    b.textContent = label;
    b.onclick = () => { dialog.close("cancel"); run(); };
    return b;
  }));
  dialog.returnValue = "cancel";
  dialog.showModal();
  if (!input.hidden) input.select();
  return new Promise(done => dialog.addEventListener("close", () => done(dialog.returnValue === "ok" ? (input.hidden ? true : input.value.trim()) : null), { once: true }));
}

const projectOfSelection = () => (state.selected || state.open).split("/")[0] || state.projects[0] || "inbox";
async function newPage(project = projectOfSelection()) {
  const name = await ask("New page (project/page)", { value: project + "/", ok: "Create" });
  if (!name) return;
  flush();
  const page = name.includes("/") ? name : project + "/" + name;
  post("create", { page, text: "# " + page.split("/")[1] + "\n\n" });
}
async function newProject() {
  const name = await ask("New project", { value: "", ok: "Create" });
  if (name) post("newProject", { page: name });
}
async function rename(name = state.selected || state.open) {
  if (!name) return;
  if (name.includes("/")) {
    const to = await ask("Rename or move " + name, { value: name, ok: "Rename" });
    if (to && to !== name) { flush(); post("move", { page: name, to }); }
  } else {
    const to = await ask("Rename project " + name, { value: name, ok: "Rename" });
    if (to && to !== name) { flush(); post("renameProject", { page: name, to }); }
  }
}
async function remove(name = state.selected || state.open) {
  if (!name.includes("/")) return;
  if (await ask("Delete " + name + "?\nIt goes to the trash and can be brought back.", { ok: "Delete" })) { flush(); post("delete", { page: name }); }
}

function moreMenu() {
  const name = state.open;
  const entries = [
    ["Recent pages", () => post("recent")],
    ["Open tasks", () => post("tasks")],
    ["Trash", () => post("trash")],
    ["Today's page   Ctrl+D", () => { flush(); post("daily"); }],
    ["Cheat sheet   F1", cheats],
  ];
  if (name) entries.unshift(["Rename or move   F2", () => rename(name)], ["History of this page", () => { flush(); post("history", { page: name }); }], ["Delete this page", () => remove(name)]);
  ask("More", { list: entries });
}
function cheats() {
  ask("Ctrl+N new page        Ctrl+Shift+N new project\nCtrl+K search          Ctrl+D today's page\nCtrl+E edit/split/read Ctrl+O outline\nCtrl+J ask Claude      Ctrl+S save now\nF2 rename              Delete (in the list) delete\nAlt+Left/Right back    Ctrl+\\ focus\nCtrl +/-/0 text size\n\n[[project/page]] or [[page]] links to a page.\n- [ ] makes a task.", { list: [["Close", () => {}]] });
}
function outline() {
  const heads = [];
  let fence = false;
  editor.value.split("\n").forEach((l, i) => {
    if (/^\s*(```|~~~)/.test(l)) fence = !fence;
    const m = !fence && l.match(/^(#{1,6}) (.*)/);
    if (m) heads.push(["\u00a0\u00a0".repeat(m[1].length - 1) + m[2], () => jumpTo(i + 1)]);
  });
  if (heads.length) ask("Outline", { list: heads });
}
function jumpTo(line) {
  if (state.mode === 2) { reader.querySelector(`[data-line="${line}"]`)?.scrollIntoView(); return; }
  const at = editor.value.split("\n").slice(0, line - 1).join("\n").length + (line > 1 ? 1 : 0);
  editor.focus();
  editor.setSelectionRange(at, at);
  const lineHeight = parseFloat(getComputedStyle(editor).lineHeight);
  editor.scrollTop = Math.max(0, (line - 4) * lineHeight);
}

// ---- search ----
const hits = $("hits"), search = $("search");
let shown = [], on = 0;
function showHits(list) {
  shown = list;
  on = 0;
  hits.innerHTML = list.map((h, i) => `<li data-i="${i}" class="${i ? "" : "on"}"><b>${escapeHtml(h.label)}</b>${escapeHtml(h.text)}</li>`).join("") || (state.query ? "<li>Nothing found</li>" : "");
  hits.hidden = !hits.innerHTML;
}
function closeHits() { hits.hidden = true; shown = []; state.query = ""; search.value = ""; }
function pick(i) {
  const h = shown[i];
  if (!h) return;
  closeHits();
  h.run();
}
search.addEventListener("input", () => {
  const q = search.value.trim();
  state.query = q;
  clearTimeout(search.timer);
  if (!q) return showHits([]);
  search.timer = setTimeout(() => {
    flush();
    if (q === "tasks") post("tasks", { text: q });
    else post("search", { text: q });
  }, 150);
});
search.addEventListener("keydown", e => {
  if (e.key === "ArrowDown" || e.key === "ArrowUp") {
    e.preventDefault();
    if (!shown.length) return;
    on = (on + (e.key === "ArrowDown" ? 1 : shown.length - 1)) % shown.length;
    [...hits.children].forEach((li, i) => li.classList.toggle("on", i === on));
    hits.children[on].scrollIntoView({ block: "nearest" });
  } else if (e.key === "Enter") pick(on);
  else if (e.key === "Escape") { closeHits(); editor.focus(); }
});
hits.addEventListener("click", e => { const li = e.target.closest("li[data-i]"); if (li) pick(+li.dataset.i); });

// ---- Ask Claude ----
const LIMIT = 20000;
async function askClaude(question) {
  const from = editor.selectionStart, to = editor.selectionEnd, marked = to > from;
  const text = marked ? editor.value.slice(from, to) : editor.value;
  if (!text.trim()) return say("There is no text to ask about.");
  if (text.length > LIMIT) return say("Too long to send. Mark a part of it.");
  state.asked = { page: state.open, from: marked ? from : 0, to: marked ? to : editor.value.length, text, result: "" };
  $("ask-head").textContent = `Claude, about the ${marked ? "marked text" : "whole page"} (${text.length} characters)`;
  $("answer").textContent = "…";
  for (const id of ["ask-replace", "ask-below", "ask-copy"]) $(id).disabled = true;
  $("ask").hidden = false;
  post("ask", { text: question + "\n\n<text>\n" + text + (text.endsWith("\n") ? "" : "\n") + "</text>\n" });
}
function askMenu() {
  if (!state.open || state.mode === 2) return;
  const task = (label, question) => [label, () => askClaude(question)];
  ask("Ask Claude about the marked text or the page", { list: [
    task("Translate", "Translate the text into English. If it is English already, translate it into German."),
    task("Shorten", "Sum up the text in a few sentences, in its own language."),
    task("Explain", "Explain the text in simple words. Use German unless the text is English."),
    task("Correct", "Correct spelling and grammar. Keep language, tone, format and Markdown marks. Keep [[links]] as they are."),
    ["Own question…", async () => { const q = await ask("Question about the marked text or page:", { value: "" }); if (q) askClaude(q); }],
  ] });
}
function useAnswer(below) {
  const a = state.asked;
  if (!a || a.page !== state.open) return say("That answer belongs to another page.");
  let at = editor.value.indexOf(a.text, a.from) === a.from ? a.from : editor.value.indexOf(a.text);
  if (at < 0) return say("The text has changed since you asked. Copy the answer instead.");
  const end = at + a.text.length;
  put(below ? end : at, end, below ? "\n\n" + a.result : a.result);
  $("ask").hidden = true;
}
$("ask-replace").onclick = () => useAnswer(false);
$("ask-below").onclick = () => useAnswer(true);
$("ask-copy").onclick = () => post("copy", { text: state.asked?.result || "" });
$("ask-close").onclick = () => { $("ask").hidden = true; state.asked = null; post("askStop"); };

// ---- editing ----
// insertText keeps the edit in the editor's undo history.
function put(from, to, text) {
  editor.focus();
  editor.setSelectionRange(from, to);
  document.execCommand("insertText", false, text);
}
$("tools").addEventListener("click", e => {
  const b = e.target.closest("button");
  if (!b) return;
  const from = editor.selectionStart, to = editor.selectionEnd;
  if (b.dataset.put !== undefined) {
    const start = editor.value.lastIndexOf("\n", from - 1) + 1;
    put(start, start, b.dataset.put);
  } else if (b.dataset.wrap) {
    const [open, close] = b.dataset.wrap.split(",");
    put(from, to, open + editor.value.slice(from, to) + close);
    editor.setSelectionRange(from + open.length, to + open.length);
  }
});
editor.addEventListener("input", () => { touched(); layout(); countWords(); });
editor.addEventListener("scroll", () => { paint.scrollTop = editor.scrollTop; });
editor.addEventListener("keydown", e => {
  if (e.key === "Tab") { e.preventDefault(); put(editor.selectionStart, editor.selectionEnd, "    "); return; }
  if (e.key !== "Enter" || e.shiftKey || editor.selectionStart !== editor.selectionEnd) return;
  // A list goes on by itself; Enter on an empty item ends it.
  const at = editor.selectionStart;
  const start = editor.value.lastIndexOf("\n", at - 1) + 1;
  const m = editor.value.slice(start, at).match(/^(\s*)([-*+]|\d+\.) (\[[ xX]\] )?(.*)$/);
  if (!m) return;
  e.preventDefault();
  if (!m[4]) return put(start, at, "");
  const mark = /\d/.test(m[2]) ? parseInt(m[2], 10) + 1 + "." : m[2];
  put(at, at, "\n" + m[1] + mark + " " + (m[3] ? "[ ] " : ""));
});

reader.addEventListener("click", e => {
  const box = e.target.closest("input[type=checkbox]");
  if (box) { e.preventDefault(); flush(); post("toggle", { page: state.open, line: +box.dataset.line }); return; }
  const a = e.target.closest("a");
  if (!a) return;
  if (a.dataset.url) post("browse", { text: a.dataset.url });
  else if (a.dataset.page) go(a.dataset.page);
});

// ---- the list of pages ----
tree.addEventListener("click", e => {
  const b = e.target.closest("button");
  if (!b) return;
  state.selected = b.dataset.name;
  if (b.classList.contains("project")) {
    state.folded.has(b.dataset.name) ? state.folded.delete(b.dataset.name) : state.folded.add(b.dataset.name);
    drawTree();
  } else go(b.dataset.name);
});
tree.addEventListener("focusin", e => { if (e.target.dataset.name) state.selected = e.target.dataset.name; });
tree.addEventListener("focusout", e => { if (!tree.contains(e.relatedTarget)) state.selected = ""; });
tree.addEventListener("keydown", e => {
  if (e.key === "Delete") return remove(state.selected);
  if (e.key !== "ArrowDown" && e.key !== "ArrowUp") return;
  e.preventDefault();
  const all = [...tree.children];
  all[all.indexOf(document.activeElement) + (e.key === "ArrowDown" ? 1 : -1)]?.focus();
});
tree.addEventListener("dragstart", e => e.dataTransfer.setData("text/plain", e.target.dataset.name));
tree.addEventListener("dragover", e => e.preventDefault());
tree.addEventListener("drop", e => {
  e.preventDefault();
  const page = e.dataTransfer.getData("text/plain");
  const onto = e.target.closest("button")?.dataset.name.split("/")[0];
  if (!page.includes("/") || !state.pages.includes(page) || !onto || page.split("/")[0] === onto) return;
  flush();
  post("move", { page, to: onto + "/" + page.split("/")[1] });
});

// ---- keys and buttons ----
function zoom(step) {
  const now = parseInt(getComputedStyle(document.documentElement).getPropertyValue("--size"), 10);
  document.documentElement.style.setProperty("--size", (step ? Math.min(28, Math.max(10, now + step)) : 16) + "px");
}
function cycle() { state.mode = (state.mode + 1) % 3; layout(); draw(); (state.mode === 2 ? reader : editor).focus(); }
document.addEventListener("keydown", e => {
  if ($("dialog").open) return;
  const run = f => { e.preventDefault(); f(); };
  if (e.key === "F1") run(cheats);
  else if (e.key === "F2") run(() => rename());
  else if (e.altKey && e.key === "ArrowLeft") run(() => travel(state.back, state.forward));
  else if (e.altKey && e.key === "ArrowRight") run(() => travel(state.forward, state.back));
  if (!e.ctrlKey || e.altKey) return;
  const key = e.key.toLowerCase();
  if (key === "n") run(() => e.shiftKey ? newProject() : newPage());
  else if (key === "k" || key === "f") run(() => { document.body.classList.remove("focus"); search.select(); });
  else if (key === "s") run(() => flush(true));
  else if (key === "e") run(cycle);
  else if (key === "d") run(() => { flush(); post("daily"); });
  else if (key === "j") run(askMenu);
  else if (key === "o") run(outline);
  else if (key === "\\") run(() => document.body.classList.toggle("focus"));
  else if (key === "=" || key === "+") run(() => zoom(1));
  else if (key === "-") run(() => zoom(-1));
  else if (key === "0") run(() => zoom(0));
});
$("new-page").onclick = () => newPage();
$("new-project").onclick = newProject;
$("view-mode").onclick = cycle;
$("ask-open").onclick = askMenu;
$("more").onclick = moreMenu;
$("theirs").onclick = () => { $("conflict").hidden = true; state.dirty = false; post("keepMine"); };
$("mine").onclick = () => { $("conflict").hidden = true; clearTimeout(state.timer); state.dirty = false; state.stuck = false; state.saving = true; post("save", { page: state.open, text: editor.value, force: true }); };

// ---- what the Blood side says ----
function say(text) {
  $("status").textContent = text;
  clearTimeout(say.timer);
  say.timer = setTimeout(() => { $("status").textContent = ""; }, 6000);
}
function countWords() {
  // List numbers and checkboxes are markup, and so is anything without a letter or digit.
  const text = editor.value.replace(/^\s*(?:[-*+]\s+\[[ xX]\]|\d+[.)])(?=\s|$)/gm, "");
  const n = state.open ? text.split(/\s+/).filter(w => /[\p{L}\p{N}]/u.test(w)).length : 0;
  $("words").textContent = state.open ? n + (n === 1 ? " word" : " words") : "";
}
function setText(text) {
  editor.value = text;
  state.dirty = false;
  draw();
  layout();
  countWords();
}
const when = t => t.replace("T", " ").replace("Z", " UTC").slice(0, 16);
window.receive = m => {
  switch (m.kind) {
    case "tree":
      state.projects = m.projects;
      state.pages = m.pages;
      state.root = m.root;
      drawTree();
      break;
    case "page": {
      const same = state.open === m.page;
      state.open = m.page;
      $("conflict").hidden = true;
      state.saving = state.stuck = false;
      setText(m.text);
      if (!same) editor.scrollTop = 0;
      state.folded.delete(m.page.split("/")[0]);
      $("back").innerHTML = m.pages.length ? "Linked from " + m.pages.map(p => `<button data-name="${escapeHtml(p)}">${escapeHtml(p)}</button>`).join("") : "";
      drawTree();
      if (m.number) jumpTo(m.number);
      else if (!same && state.mode !== 2) { editor.focus(); editor.setSelectionRange(editor.value.length, editor.value.length); }
      break;
    }
    case "changed":
      if (m.page !== state.open || state.dirty || state.saving || state.stuck) break;
      setText(m.text);
      post("adopt", { page: state.open });
      break;
    case "closed":
      state.open = "";
      $("back").textContent = "";
      setText("");
      drawTree();
      break;
    case "saved": state.saving = false; state.stuck = false; $("conflict").hidden = true; break;
    case "conflict": state.saving = false; state.stuck = true; $("conflict").hidden = false; break;
    case "hits":
      showHits(m.hits.map(h => ({ label: h.page + ":" + h.line, text: h.text, run: () => go(h.page, h.line) })));
      break;
    case "recent":
      ask("Recent pages", { list: m.items.slice(0, 40).map(i => [i.page + "   " + when(i.time), () => go(i.page)]) });
      break;
    case "trash":
      ask(m.items.length ? "Trash: choose a page to bring it back" : "The trash is empty.", { list: m.items.map(i => [i.page + "   " + when(i.time), () => post("untrash", { page: i.page })]) });
      break;
    case "history":
      ask(m.pages.length ? "Restore an earlier state of " + m.page : "No earlier states yet.", { list: m.pages.slice().reverse().map(id => [when(new Date(Number(id.slice(0, 13))).toISOString()), () => post("restore", { page: m.page, text: id })]) });
      break;
    case "answer":
      if (!state.asked) break;
      state.asked.result = m.text.trim();
      $("answer").textContent = state.asked.result;
      for (const id of ["ask-replace", "ask-below", "ask-copy"]) $(id).disabled = false;
      break;
    case "askFailed": if (state.asked) $("answer").textContent = m.text.trim(); break;
    case "say": state.saving = false; say(m.text); break;
    case "flush": flush(); post("quit"); break;
  }
};
$("back").addEventListener("click", e => { const b = e.target.closest("button"); if (b) go(b.dataset.name); });
window.addEventListener("blur", () => flush());

layout();
post("ready");

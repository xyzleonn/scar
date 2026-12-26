<p align="center">
  <picture>
    <source media="(prefers-reduced-motion: reduce)" srcset="assets/banner.png">
    <img src="assets/banner.webp" alt="BLOOD NOTES — local-first Markdown notes app with Blood CLI and C++/Qt6 desktop window" width="100%" />
  </picture>
</p>

<p align="center">
  local-first markdown notes in project folders (<code>~/Documents/Notes</code> or <code>$NOTES_DIR</code>).<br/>
  <strong>Blood</strong> CLI core for humans & coding agents · <strong>C++/Qt6</strong> desktop window styled in pure Blood (<code>0px</code>, <code>#0a0a0a</code>, <code>#dc1f3a</code>).
</p>

<p align="center">
  <img src="assets/divider.svg" width="100%" alt="" />
</p>

## `▸` features

### desktop window (`notes-window`)
- **3-way view toggle (`Ctrl+E`):** cycles `Edit → Split → Read` (side-by-side editing on wide / 4K monitors).
- **Live outline (`Ctrl+O`):** collapsible heading list; click jumps directly to the line.
- **Slash-commands (`Ctrl+/`):** `/h1`, `/h2`, `/task`, `/table`, `/code`, `/quote`, `/date`, `/hr`, `/ask`.
- **Quick-capture (`notes-window --capture`):** minimal floating Blood input that appends directly to `inbox/YYYY-MM-DD.md` (ideal for a Hyprland hotkey).
- **Ask Claude (`Ctrl+J`):** streams answers live with a Blood-styled **Diff** preview before replacing, clear 120s timeout handling, and zero tool access.
- **Blood-styled dialogs:** custom sharp `0px` `#0a0a0a` / `#dc1f3a` confirm & warning dialogs (no stock green icons).
- **Spell check (DE/EN)**, interactive tables, drag-to-move pages, trash & recent, wiki-links `[[page]]`, and history.

### Blood CLI (`notes`)
- Core commands: `projects`, `list`, `read`, `new`, `append`, `replace`, `done`, `move`, `delete`, `recent`, `trash`, `untrash`, `search`, `links`, `tasks`, `history`, `restore`, `open`, `outline`, `guide`.
- **`notes doctor [--json]`** — checks all pages for broken `[[links]]`, empty notes, and invalid UTF-8.
- **`notes tags [--project P] [--json]`** — collects `#tags` outside code blocks with counts.
- **`notes daily [--text T]`** — creates or appends to `daily/YYYY-MM-DD.md`.
- Bounded history rotation: keeps the newest **50** states per page in `.history/`.

<p align="center">
  <img src="assets/divider.svg" width="100%" alt="" />
</p>

## `▸` install

dependencies (arch / cachyos):
`blood` (0.0.23) · `qt6-base` · `clang` · `enchant` · `hunspell-de` · `hunspell-en_us`

```sh
git clone https://github.com/xyzleonn/blood-notes.git
cd blood-notes
chmod +x install.sh
./install.sh
```

> **Note:** Also installed automatically when installing [`blood-dotfiles`](https://github.com/xyzleonn/blood-dotfiles).

<p align="center">
  <img src="assets/divider.svg" width="100%" alt="" />
</p>

## `▸` for agents

One line in your agent's instructions is enough:

```text
Project notes are in `notes`; run `notes guide` before using it.
```

<p align="center">
  <img src="assets/divider.svg" width="100%" alt="" />
</p>

<sub>design language derived from <a href="https://blood-lang.org">blood-lang.org</a> (see <a href="DESIGN.md">DESIGN.md</a>).</sub>

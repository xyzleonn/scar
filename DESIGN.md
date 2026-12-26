# Design Language: Blood

Derived from https://blood-lang.org and `anomalyco/blood` (`site/`), as of 2026-12-25.

## In short

Near-black ground, a single accent color (blood red), monospace everywhere, generous whitespace.
No glossy cards, no decorative gradients. Artwork is drawn in **fine grain**: the subject is a rounded
solid, lit like a small moon and dithered into red dots, annotated like a star chart.

## Colors

| Role | Value |
|---|---|
| Ground | `#0a0a0a` |
| Surface (command bar) | `#131211` |
| Accent | `#dc1f3a` |
| Accent hover / pressed | `#f23652` / `#c0182f` |
| Warning in accent tone | `#ff4057` |
| Text | `#ffffff` |
| Heading | `#f2f2f2` |
| Secondary text | `#a2a2a2` (narrow: `#8a8a8a`) |
| Muted text | `#686868` |
| Hairline divider | `#262626` / `#1d1d1d` |
| Illustration paper / ink | `#edece7` / `#0c0c0c` |

Syntax colors: keyword `#dc1f3a`, type `#a8a195`, string & number `#d1bc8c`,
punctuation & comment `#686868` (comment italic), code `#e3e1dd`.

## Typography

| Role | Font | Details |
|---|---|---|
| Body & UI | JetBrainsMono Nerd Font (as in Bloodline), then other Nerd fonts, OpenMono | 15–16 px, line-height 1.65 |
| Section titles | OpenMono Cond 500 | UPPERCASE, 1.3×, tracking `.04em` |
| Wordmark | Anton | bone capitals, in artwork only |

Fallback: `Open Mono, IBM Plex Mono, monospace`. Both families are licensed under SIL OFL.
Files: `site/vendor/landing-base/public/fonts/` (bundled locally in `fonts/blood/`).

## Grain Art

Drawn by `tools/assets.blood` (`blood run tools/assets.blood`). Change the pictures there, not by hand.

| Part | Value |
|---|---|
| Ground | `#0c0c0c`, sparse stars |
| Red (in use) | `#430f18` `#7a1826` `#b12235` `#ff96a0`; selection in bone `#e9e6e0` |
| Grey (kept beside it) | `#3f3e3c` `#72716d` `#a5a39f` `#d6d4ce`; selection in red `#e8344c` |
| Grain | 2 px cells with a hairline mesh, ordered dither mixed with noise |
| Light | from the upper left, a few craters, one bright burst at the selected spot |
| Annotations | one crosshair, two round nodes, thin angled leader lines, mono names of real features |
| Title | Anton capitals stored as outlines, mono tagline, short red rule, `FIG.01`, `DRAWN IN BLOOD` |

**Scar's subject** is a stitched scar: one long rising stroke crossed by three stitches. The banner labels
`inbox`, `projects` and `agents`.

| File | Use |
|---|---|
| `assets/hero.svg` | README banner, 1280 x 640 (`hero-grey.svg` is the alternate) |
| `gui/art.h` | the window's header mark, wordmark and empty-page drawing, painted by `gui/brand.h`; the window also has a 2 px red top line |
| `gui/scar.svg` | app icon, coarser grain and heavier strokes (`scar-grey.svg` is the alternate) |

No pixel art and no flat vector marks. Below about 32 px leave out craters and the crosshair.

## Components

- **Tabs:** text only, UPPERCASE, 24 px gap. Inactive 45% opacity, active full with a red underline.
- **Command bar:** flat `#131211` surface, muted `copy` on the right.
- **Links:** red, with `↗`.
- **Action hint:** muted explanation, then red `▸` and white hint text.
- **Status:** word as a stamp (`BOTH OPEN`), muted sentence beside it.
- **Bars:** dithered red against hatched grey.
- **Diff:** dark red / dark green row backgrounds.

## Layout

- Spacing scale: 8, 16, 32, 64, 128 px.
- Page max width 1200 px, margin `clamp(16px, 4vw, 48px)`.
- Two columns: title on the left (260 px), copy on the right.
- Generous section gaps (72–136 px).
- Small radii (2–6 px; `0px` sharp in `blood-dotfiles`), virtually no shadows.

## Motion & Tone

- Color transitions 120–160 ms, highlights slide 240 ms with `cubic-bezier(.3,.7,.2,1)`.
- Respects `prefers-reduced-motion`.
- Short, dry synthesized clicks (`site/Click.ts`), muteable.

## Voice

Lowercase body prose, short factual sentences, numbers over adjectives,
honest warnings ("early pre-alpha.").

## Do Not Reuse

- The Anomaly footer logo belongs to the company, not to third-party tools.
- The site also contains a pink alternate theme (`Kawaii.css`). This file covers only the red theme.

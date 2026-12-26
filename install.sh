#!/usr/bin/env bash
# Build and install Scar: Blood CLI (`scar`) + Qt6 desktop window (`scar-window`).
# `notes` and `notes-window` stay as links, so older hotkeys and agent instructions keep working.
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$HOME/.local/bin"

if command -v blood >/dev/null 2>&1; then
    echo "▸ Building scar CLI (Blood)..."
    (cd "$ROOT/app" && blood build scar.main -o "$ROOT/scar-bin" --release)
    rm -f "$HOME/.local/bin/scar"
    cp "$ROOT/scar-bin" "$HOME/.local/bin/scar"
    chmod +x "$HOME/.local/bin/scar"
    ln -sfn scar "$HOME/.local/bin/notes"
    echo "  installed: $HOME/.local/bin/scar"
else
    echo "▸ Warning: 'blood' compiler not found on PATH — skipping CLI build."
fi

if [[ -x "$ROOT/gui/install.sh" ]]; then
    echo "▸ Building scar-window GUI (C++/Qt6)..."
    "$ROOT/gui/install.sh"
fi

echo "▸ Done. Run 'scar guide' or launch 'scar-window'."

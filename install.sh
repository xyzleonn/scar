#!/usr/bin/env bash
# Build and install blood-notes: Blood CLI (`notes`) + Qt6 desktop window (`notes-window`).
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
mkdir -p "$HOME/.local/bin"

if command -v blood >/dev/null 2>&1; then
    echo "▸ Building notes CLI (Blood)..."
    (cd "$ROOT/app" && blood build notes.main -o "$ROOT/notes-bin" --release)
    cp "$ROOT/notes-bin" "$HOME/.local/bin/notes"
    chmod +x "$HOME/.local/bin/notes"
    echo "  installed: $HOME/.local/bin/notes"
else
    echo "▸ Warning: 'blood' compiler not found on PATH — skipping CLI build."
fi

if [[ -x "$ROOT/gui/install.sh" ]]; then
    echo "▸ Building notes-window GUI (C++/Qt6)..."
    "$ROOT/gui/install.sh"
fi

echo "▸ Done. Run 'notes guide' or launch 'notes-window'."

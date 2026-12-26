#!/bin/sh
# Builds the window and installs it for this user, with an entry in the app menu.
set -e
cd "$(dirname "$0")"
./build.sh
bin="$HOME/.local/bin"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
mkdir -p "$bin" "$data/applications" "$data/icons/hicolor/scalable/apps"
install -m 755 build/notes-window "$bin/notes-window"
install -m 644 notes.svg "$data/icons/hicolor/scalable/apps/notes.svg"
cat > "$data/applications/notes.desktop" <<ENTRY
[Desktop Entry]
Type=Application
Name=Notes
Comment=Markdown notes in project folders
Exec="$bin/notes-window"
Icon=notes
Terminal=false
Categories=Utility;TextEditor;
ENTRY
if command -v update-desktop-database >/dev/null; then update-desktop-database "$data/applications"; fi
echo "installed: $bin/notes-window"

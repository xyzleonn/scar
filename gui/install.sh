#!/bin/sh
# Builds the window and installs it for this user, with an entry in the app menu.
set -e
cd "$(dirname "$0")"
./build.sh
bin="$HOME/.local/bin"
data="${XDG_DATA_HOME:-$HOME/.local/share}"
mkdir -p "$bin" "$data/applications" "$data/icons/hicolor/scalable/apps"
install -m 755 build/scar-window "$bin/scar-window"
ln -sfn scar-window "$bin/notes-window"
install -m 644 scar.svg "$data/icons/hicolor/scalable/apps/scar.svg"
# the menu entry and icon from before the rename
rm -f "$data/applications/notes.desktop" "$data/icons/hicolor/scalable/apps/notes.svg"
cat > "$data/applications/scar.desktop" <<ENTRY
[Desktop Entry]
Type=Application
Name=Scar
Comment=Markdown notes in project folders
Exec="$bin/scar-window"
Icon=scar
Terminal=false
Categories=Utility;TextEditor;
ENTRY
if command -v update-desktop-database >/dev/null; then update-desktop-database "$data/applications"; fi
echo "installed: $bin/scar-window"

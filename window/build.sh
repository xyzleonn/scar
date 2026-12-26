#!/bin/sh
# Builds the Blood window from the command's own sources plus window/.
#   window/build.sh        -> window/build/scar-blood
#   window/build.sh test   -> run the window's tests
set -eu
here=$(cd "$(dirname "$0")" && pwd)
pkg="$here/build/pkg"
rm -rf "$pkg"
mkdir -p "$pkg"
for f in "$here"/../app/*.blood; do
    case "${f##*/}" in
        package.blood) ;;
        main.blood) sed "s/^pub fn main() -> u8/pub fn cli_main() -> u8/" "$f" > "$pkg/main.blood" ;;
        *) cp "$f" "$pkg/" ;;
    esac
done
cp -f "$here"/*.blood "$pkg/"
cp "$here/package.lock" "$pkg/"
[ ! -f "$here/host.c" ] || cp "$here/host.c" "$pkg/"
export BLOOD_CC="$here/gtk-cc"
cd "$pkg"
case "${1:-build}" in
    test) blood test ./*_tests.blood ;;
    *) blood build scar.main --release -o "$here/build/scar-blood" ;;
esac

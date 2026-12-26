#!/bin/sh
# Starts the Blood window, building it first if it is not there yet.
here=$(cd "$(dirname "$0")" && pwd)
[ -x "$here/build/scar-blood" ] || "$here/build.sh" || exit 1
exec "$here/build/scar-blood" "$here/view"

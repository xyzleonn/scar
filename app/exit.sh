#!/bin/sh
# Exit codes of the built `notes`: 0 done, 1 refused, 2 wrong call.
# usage: exit.sh path/to/notes
bin=$(realpath "$1")
dir=$(mktemp -d)
trap 'chmod -R u+rwx "$dir"; rm -rf "$dir"' EXIT
export NOTES_DIR="$dir"
bad=0
want() {
    code=$1
    shift
    "$bin" "$@" >/dev/null 2>&1
    got=$?
    if [ "$got" != "$code" ]; then
        echo "notes $*: exit $got, wanted $code"
        bad=1
    fi
}
want 0 new p/a --text "[[b]]"
want 0 new q/b
want 1 new p/a
want 1 read p/fehlt
want 1 list nix
want 2 bogus
want 1 history p/fehlt
want 0 history p/a
want 0 append p/a mehr
id=$("$bin" history p/a | head -1 | cut -d' ' -f1)
chmod 444 "$dir/p/a.md"
want 1 restore p/a "$id"
chmod 644 "$dir/p/a.md"
want 0 restore p/a "$id"
chmod 000 "$dir/q"
want 0 list
want 0 search x
want 0 tasks
want 0 links p/a
[ "$bad" = 0 ] && echo "exit codes ok"
exit "$bad"

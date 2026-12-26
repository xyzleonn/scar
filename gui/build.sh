#!/bin/sh
# Builds the window and its tests into gui/build/.
set -e
cd "$(dirname "$0")"
mkdir -p build
flags="-std=c++20 -O1 -fPIC -Wall -Wextra $(pkg-config --cflags --libs Qt6Widgets Qt6Network enchant-2 glib-2.0)"
clang++ main.cpp -o build/notes-window $flags
clang++ test.cpp -o build/notes-window-test $flags

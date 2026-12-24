#!/bin/sh
# Regenerates tests/host/golden_rooms.txt (EventHelper.roll, chests) from the user's own desktop-1.0.jar
# (extracted into local/jar by hand).
set -e
cd "$(dirname "$0")/.."
JAR=$(find local/jar -name desktop-1.0.jar | head -1)
[ -n "$JAR" ] || { echo "extract desktop-1.0.jar into local/jar first (see docs/testing.md)"; exit 1; }
mkdir -p build/java
javac -cp "$JAR" -d build/java tools/java/DumpRooms.java
SEP=":"; case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) SEP=";";; esac
java -cp "$JAR$SEP""build/java" DumpRooms tests/host/golden_rooms.txt

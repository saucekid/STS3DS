#!/bin/sh
# Regenerates tests/host/golden_relics.txt from the user's own desktop-1.0.jar (extracted into local/jar by hand)
# and build/gen/relics.txt (make gen).
set -e
cd "$(dirname "$0")/.."
JAR=$(find local/jar -name desktop-1.0.jar | head -1)
[ -n "$JAR" ] || { echo "extract desktop-1.0.jar into local/jar first (see docs/testing.md)"; exit 1; }
[ -f build/gen/relics.txt ] || { echo "run make gen first (build/gen/relics.txt)"; exit 1; }
mkdir -p build/java
javac -cp "$JAR" -d build/java tools/java/DumpRelics.java
SEP=":"; case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) SEP=";";; esac
java -cp "$JAR$SEP""build/java" DumpRelics build/gen/relics.txt tests/host/golden_relics.txt

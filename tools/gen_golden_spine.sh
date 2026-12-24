#!/bin/sh
# Regenerates local/golden/spine.txt (git-ignored: game-derived) from the user's own desktop-1.0.jar and sts-assets:
# the game's Spine runtime looping each creature's idle animation, as a black-box reference for src/spine.
set -e
cd "$(dirname "$0")/.."
JAR=$(find local/jar -name desktop-1.0.jar | head -1)
[ -n "$JAR" ] || { echo "extract desktop-1.0.jar into local/jar first (see docs/testing.md)"; exit 1; }
mkdir -p build/java local/golden
javac -cp "$JAR" -d build/java tools/java/DumpSpine.java
SEP=":"; case "$(uname -s)" in MINGW*|MSYS*|CYGWIN*) SEP=";";; esac
M=sts-assets/images/monsters/theBottom
java -cp "$JAR$SEP""build/java" DumpSpine local/golden/spine.txt \
  sts-assets/images/characters/ironclad/idle Idle $M/cultist waving $M/jawWorm idle $M/louseRed idle $M/louseGreen idle \
  $M/slimeAltS idle $M/slimeS idle $M/slimeAltM idle $M/slimeM idle $M/slimeAltL idle $M/slimeL Idle \
  $M/blueSlaver idle $M/redSlaver idle $M/looter idle $M/fungi Idle \
  $M/angryGremlin idle $M/thiefGremlin animation $M/fatGremlin animation $M/femaleGremlin idle $M/wizardGremlin animation \
  $M/nobGremlin animation $M/lagavulin Idle_1 $M/lagavulin Idle_2 $M/sentry idle \
  $M/lagavulin "mix Attack Idle_2 0.25, mix Hit Idle_2 0.25, mix Idle_1 Idle_2 0.5, set Idle_1 loop, @30, set Coming_out once, add Idle_2 loop 0, @200, set Attack once, add Idle_2 loop 0, @215, set Hit once, add Idle_2 loop 0, end 400" \
  $M/sentry "mix idle attack 0.1, mix idle spaz1 0.1, mix idle hit 0.1, set idle loop, ets 2, @20, set attack once, add idle loop 0, @100, set hit once, add idle loop 0, end 220" \
  sts-assets/images/characters/ironclad/idle "mix Hit Idle 0.1, set Idle loop, ets 0.6, @20, set Hit once, ets 0.6, add Idle loop 0, @45, set Hit once, ets 0.6, add Idle loop 0, end 200" \
  $M/louseRed "set idle loop, @10, set transitiontoclosed once, add idle+closed loop 0, @80, set transitiontoopened once, add rear once 0, add idle loop 0, end 300" \
  $M/jawWorm "set idle loop, @10, set chomp once, add idle loop 0, @90, set tailslam once, add idle loop 0, end 260" \
  $M/fungi "set Idle loop, @10, set Attack once, add Idle loop 0, @40, set Hit once, add Idle loop 0, end 150"

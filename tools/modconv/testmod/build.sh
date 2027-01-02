#!/bin/bash
# Compiles the test mods into build/mods/ExampleMod.jar and ProbeMod.jar against the user's own game: build.sh [SlayTheSpire folder]
set -e; cd "$(dirname "$0")"; G="${1:-C:/Program Files (x86)/Steam/steamapps/common/SlayTheSpire}"; R=../../..; O=$R/build/mods
rm -rf $O/stub; mkdir -p $O/stub; CP="$G/desktop-1.0.jar;$R/mods/ModTheSpire/ModTheSpire.jar"
quiet() { grep -v "^warning\|^[0-9]* warning\|^Note" || true; }
javac -nowarn --release 8 -cp "$CP" -d $O/stub $(find stubs -name "*.java") 2>&1 | quiet
one() {  # name, sources, resources
    rm -rf $O/cls; mkdir -p $O/cls
    javac -nowarn --release 8 -cp "$CP;$O/stub" -d $O/cls $(find $2 -name "*.java") 2>&1 | quiet
    cp -r $3/* $O/cls; python -c "import shutil,os; shutil.make_archive(r'$O/$1','zip',r'$O/cls'); os.replace(r'$O/$1.zip',r'$O/$1.jar')"; unzip -l $O/$1.jar | tail -1
}
one ExampleMod src resources; one ProbeMod probe/src probe/resources

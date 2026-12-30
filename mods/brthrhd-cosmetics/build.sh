#!/bin/bash
# Builds both BRTHRHD Cosmetics jars into dist/, which the launcher bundles (launcher/resources/brthrhd/cosmetics.qrc).
# Needs JDK 25 (JAVA_HOME) and Python with numpy and Pillow.
set -e
cd "$(dirname "$0")"
python3 designs.py
python3 paint.py
python3 badges.py
python3 loadout.py
for v in mc26 mc1_21_11; do (cd $v && rm -f build/libs/*.jar && ./gradlew --no-daemon -q build); done
cp mc26/build/libs/brthrhd-cosmetics-*+mc26.*.jar dist/brthrhd-cosmetics-mc26.jar
cp mc1_21_11/build/libs/brthrhd-cosmetics-*+mc1.21.11.jar dist/brthrhd-cosmetics-mc1.21.11.jar
ls -l dist

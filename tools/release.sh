#!/bin/sh
# Builds release/SovietSignals-VERSION.zip and workshop/item. Publishes nothing.
set -e
cd "$(dirname "$0")/.."
V=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/mod.cpp); D=release/SovietSignals-$V
./build.sh >/dev/null 2>&1; rm -rf "$D" "$D.zip"; mkdir -p "$D/loader" "$D/media_soviet/editor"
cp build/SovietSignals.dll assets/SovietSignals.ini README.md LICENSE "$D/"; cp build/xinput9_1_0.dll "$D/loader/"; printf 'SovietSignals.dll\r\n' > "$D/loader/mods.txt"
for i in oneway path double; do cp assets/$i.png "$D/media_soviet/editor/soviet_signals_$i.png"; done
(cd release && python3 -c "import shutil,sys; shutil.make_archive(sys.argv[1],'zip','.',sys.argv[1])" "SovietSignals-$V"); python3 -m zipfile -l "$D.zip"
[ ! -f workshop/OWNER ] || tools/item.sh  # only on the machine that uploads to the Workshop

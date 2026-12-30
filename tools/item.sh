#!/bin/sh
# Puts workshop/item together from the newest release: item.sh [ITEM_ID]. Uploads nothing. Visibility 0 = hidden, 2 = public.
set -e
cd "$(dirname "$0")/.."
OWNER=$(cat workshop/OWNER) # your SteamID64, not in git
V=$(sed -n 's/^#define VERSION "\(.*\)"/\1/p' src/mod.cpp); I=workshop/item; ID=${1:-3864811066}
D=release/SovietSignals-$V
# Keep the standalone ZIP flat. Both Workshop loaders scan plugins/.
test -f "$D/SovietSignals.dll"
# Preserve the staged item’s visibility across rebuilds. New items start hidden.
visibility=0
if [ -f "$I/workshopconfig.ini" ]; then
    visibility=$(awk -v id="$ID" '$1=="$ITEM_ID" {same=($2==id)} same && $1=="$VISIBILITY" {print int($2); exit}' "$I/workshopconfig.ini")
fi
rm -rf "$I"
mkdir -p "$I/plugins"
cp "$D/SovietSignals.dll" "$D/SovietSignals.ini" "$I/plugins/"
if [ -d "$D/media_soviet" ]; then cp -r "$D/media_soviet" "$I/plugins/"; fi
cp -r "$D/loader" "$D/LICENSE" workshop/previewimage.png "$I/"
sed "s/ITEMID/$ID/" workshop/description.txt > $I/README.txt
if grep -q '"' $I/README.txt; then echo "no quotes in the description"; exit 1; fi
{ printf '$ITEM_ID %s\n\n$OWNER_ID %s\n\n$ITEM_TYPE WORKSHOP_ITEMTYPE_SCRIPT\n\n$VISIBILITY %s\n\n$ITEM_NAME "Path Signals (OpenTTD style)"\n \n$ITEM_DESC "' "$ID" "$OWNER" "${visibility:-0}"; cat $I/README.txt; printf '"\n \n$END\n'; } > $I/workshopconfig.ini

#!/bin/sh
# Boots the baseline (game's own signals) and the modded game side by side and loads the first save in the list.
cd "$(dirname "$0")/.."
base() { SS_LAB_DIR=/mnt/games/ss-baseline SS_DISPLAY=:96 python3 tools/lab.py "$@"; }
mod() { python3 tools/lab.py "$@"; }
go() { $1 start $2 $3 $4 $5 SS_FAST=1 || return; sleep ${BOOT:-32}; $1 click 420 594; sleep 3; $1 click 720 598; sleep 1.5; $1 click 1380 979; }
case "$1" in mod) go mod $2 $3;; compat) go mod --with-mp & go base --own-loader & wait;; base) go base SS_OFF=1;; release) go base --release;; tesmio) go base --tesmio --aslr $2 $3;; *) go base SS_OFF=1 & go mod & wait;; esac

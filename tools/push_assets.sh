#!/usr/bin/env bash
# Salin aset ikan (png hasil ekstrak zip) ke HP lewat adb.
# Pakai: tools/push_assets.sh <folder_png>
set -e
PKG=com.baileyz.aquarium
DST=/sdcard/Android/data/$PKG/files/.fishlive
adb shell mkdir -p "$DST"
adb push "$1"/. "$DST"/
echo "Selesai -> $DST"

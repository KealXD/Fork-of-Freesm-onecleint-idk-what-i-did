#!/usr/bin/env bash
# Packs an already-built portable Linux folder (bin/ lib/ plugins/ share/, see docs) into a
# single-file Flatpak bundle that runs on the Flathub org.freedesktop.Platform runtime.
#   usage: build-flatpak.sh <portable-folder> [output.flatpak]
# needs: flatpak, and `flatpak install flathub org.freedesktop.Platform//25.08`
set -euo pipefail
SRC="$(readlink -f "$1")"; OUT="$(readlink -f "${2:-BRTHRHD-Client.flatpak}")"
HERE="$(dirname "$(readlink -f "$0")")"; ID=io.github.KealXD.BRTHRHDClient; RT=25.08
WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT; cd "$WORK"
flatpak build-init build "$ID" org.freedesktop.Platform org.freedesktop.Platform "$RT"
A=build/files
mkdir -p $A/brthrhd $A/bin $A/share/applications $A/share/icons/hicolor/scalable/apps $A/share/metainfo
cp -a "$SRC"/bin "$SRC"/lib "$SRC"/plugins "$SRC"/share $A/brthrhd/
rm -f $A/brthrhd/lib/libgamemode.so.0                       # the runtime's GameMode client is used instead
[ -e $A/brthrhd/lib/libbz2.so.1.0 ] || cp -L "$(ldconfig -p | awk '/libbz2.so.1.0 /{print $NF; exit}')" $A/brthrhd/lib/  # runtime only has libbz2.so.1
install -m755 "$HERE/brthrhd-client.sh" $A/bin/brthrhd-client
cp "$HERE/$ID.desktop" $A/share/applications/
cp "$HERE/$ID.metainfo.xml" $A/share/metainfo/
cp "$(ls "$SRC"/share/icons/hicolor/scalable/apps/*.svg | head -1)" $A/share/icons/hicolor/scalable/apps/$ID.svg
flatpak build-finish build --command=brthrhd-client \
  --share=ipc --share=network --socket=x11 --socket=wayland --socket=pulseaudio --device=all \
  --filesystem=xdg-download:ro \
  --talk-name=org.freedesktop.Notifications --talk-name=com.feralinteractive.GameMode \
  --talk-name=org.freedesktop.Flatpak --system-talk-name=net.hadess.SwitcherooControl \
  --env=QT_QPA_PLATFORMTHEME=xdgdesktopportal
flatpak build-export repo build stable
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo repo "$OUT" "$ID" stable
echo "Wrote $OUT"

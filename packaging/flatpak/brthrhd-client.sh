#!/bin/sh
# BRTHRHD Client (Flatpak). Data lives in ~/.var/app/io.github.KealXD.BRTHRHDClient/data/BRTHRHD-Client
DIR=/app/brthrhd
export LD_LIBRARY_PATH="$DIR/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export QT_PLUGIN_PATH="$DIR/plugins"
DATA="${XDG_DATA_HOME:-$HOME/.local/share}/BRTHRHD-Client"
mkdir -p "$DATA"
exec "$DIR/bin/freesmlauncher" -d "$DATA" "$@"

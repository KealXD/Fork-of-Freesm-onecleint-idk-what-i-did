#!/usr/bin/env bash
# Fetches the macOS build of a commit from GitHub Actions (the "Build" workflow builds it on a Mac on every
# push to main) into <artifacts-dir> as BRTHRHD-Client-macOS.dmg and BRTHRHD-Client-macOS.zip.
#
#   usage: packaging/fetch-macos.sh <commit> <artifacts-dir> [timeout-minutes]
#
# Waits for the run to finish (default 60 minutes). Exits non-zero, leaving nothing behind, when the macOS
# build failed or didn't finish in time, so a release can go out without it.
set -euo pipefail
SHA="$(git rev-parse "$1")"; OUT="$(mkdir -p "$2" && readlink -f "$2")"; LIMIT="${3:-60}"
REPO="${REPO:-KealXD/Fork-of-Freesm-onecleint-idk-what-i-did}"
deadline=$(( $(date +%s) + LIMIT * 60 ))
run=""
while :; do
    [ -n "$run" ] || run="$(gh run list -R "$REPO" -w Build --commit "$SHA" -L 1 --json databaseId --jq '.[0].databaseId // empty')"
    if [ -n "$run" ]; then
        job="$(gh run view "$run" -R "$REPO" --json jobs --jq '.jobs[] | select(.name == "Build (macOS)") | .status + " " + (.conclusion // "")')"
        case "$job" in
            "completed success") break ;;
            completed*) echo "macOS build of $SHA ended: ${job#completed }" >&2; exit 1 ;;
        esac
    fi
    [ "$(date +%s)" -lt "$deadline" ] || { echo "macOS build of $SHA didn't finish in $LIMIT minutes" >&2; exit 1; }
    sleep 30
done
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
gh run download "$run" -R "$REPO" -p "BRTHRHD-Client-macOS-*" -D "$TMP"
dmg="$(find "$TMP" -name 'BRTHRHD-Client-macOS.dmg' | head -1)"; zip="$(find "$TMP" -name 'BRTHRHD-Client-macOS.zip' | head -1)"
[ -n "$dmg" ] && [ -n "$zip" ] || { echo "the run has no macOS dmg/zip" >&2; exit 1; }
cp "$dmg" "$zip" "$OUT/"
echo "Fetched the macOS build of $SHA into $OUT"

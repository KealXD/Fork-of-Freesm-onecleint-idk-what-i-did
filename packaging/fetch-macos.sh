#!/usr/bin/env bash
# Fetches the macOS build of a commit from GitHub Actions (the "Build" workflow builds it on a Mac on every
# push to main) into <artifacts-dir> as BRTHRHD-Client-macOS.dmg.
#
#   usage: packaging/fetch-macos.sh <commit> <artifacts-dir> [timeout-minutes]
#
# Waits for the run to finish (default 60 minutes), running a cancelled macOS job again once. Exits non-zero, leaving nothing behind, when the macOS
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
            "completed cancelled")
                # usually GitHub had no Mac free ("not acquired by Runner"): once the run is over, run it again once
                if [ -z "${retried:-}" ] && [ "$(gh api "repos/$REPO/actions/runs/$run" --jq .status)" = completed ]; then
                    echo "macOS build of $SHA was cancelled; running it again" >&2
                    gh api -X POST "repos/$REPO/actions/runs/$run/rerun-failed-jobs" >/dev/null && retried=1
                    sleep 60
                elif [ -n "${retried:-}" ]; then
                    echo "macOS build of $SHA was cancelled again" >&2; exit 1
                fi ;;
            completed*) echo "macOS build of $SHA ended: ${job#completed }" >&2; exit 1 ;;
        esac
    fi
    [ "$(date +%s)" -lt "$deadline" ] || { echo "macOS build of $SHA didn't finish in $LIMIT minutes" >&2; exit 1; }
    sleep 30
done
TMP="$(mktemp -d)"; trap 'rm -rf "$TMP"' EXIT
gh run download "$run" -R "$REPO" -p "BRTHRHD-Client-macOS-*.dmg" -D "$TMP"
dmg="$(find "$TMP" -name 'BRTHRHD-Client-macOS.dmg' | head -1)"
[ -n "$dmg" ] || { echo "the run has no macOS disk image" >&2; exit 1; }
cp "$dmg" "$OUT/"
echo "Fetched the macOS build of $SHA into $OUT"

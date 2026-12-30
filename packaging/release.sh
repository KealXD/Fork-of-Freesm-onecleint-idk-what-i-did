#!/usr/bin/env bash
# Publishes a BRTHRHD Client release to the update feed (the "downloads" branch of the GitHub repo).
# Every launcher checks that feed and offers the update ("Update now / Later / Skip").
#
#   usage: packaging/release.sh <build-number> <notes.txt> <artifacts-dir>
#
#   <build-number>  must be higher than the last release, and the same number the binaries were built with:
#                   cmake -DLauncher_BRTHRHD_BUILD=<build-number> ...
#   <notes.txt>     one improvement per line; shown to players in the update dialog
#   <artifacts-dir> holds any of: BRTHRHD-Client-Windows-Setup.exe, BRTHRHD-Client-Windows-Portable.zip,
#                   BRTHRHD-Client.flatpak, BRTHRHD-Client-macOS.dmg
#                   (only the ones present are offered; the last macOS one is kept when it isn't there)
set -euo pipefail
BUILD="$1"; NOTES="$(readlink -f "$2")"; ART="$(readlink -f "$3")"
VERSION="$(sed -n 's/^set(Launcher_BRTHRHD_VERSION "\([^"]*\)".*/\1/p' "$(dirname "$(readlink -f "$0")")/../CMakeLists.txt")"
REPO_URL="${REPO_URL:-$(git -C "$(dirname "$0")" remote get-url brthrhd 2>/dev/null || git -C "$(dirname "$0")" remote get-url origin)}"
WEB="https://github.com/KealXD/Fork-of-Freesm-onecleint-idk-what-i-did"
RAW="$WEB/raw/downloads"

WORK="$(mktemp -d)"; trap 'rm -rf "$WORK"' EXIT
cd "$WORK"; git init -q -b downloads
# a Windows package without one of the Qt libraries the launcher needs wouldn't start at all
if [ -f "$ART/BRTHRHD-Client-Windows-Portable.zip" ]; then
    python3 - "$ART/BRTHRHD-Client-Windows-Portable.zip" <<'PY'
import re, sys, zipfile
z = zipfile.ZipFile(sys.argv[1])
names = {n.rsplit("/", 1)[-1].lower() for n in z.namelist()}
exe = next(n for n in z.namelist() if n.endswith("/brthrhd.exe"))
needed = {m.decode() for m in re.findall(rb"\0(Qt6\w+\.dll)\0", z.read(exe))}
missing = sorted(d for d in needed if d.lower() not in names)
if missing or not needed:
    sys.exit("the Windows package lacks " + (", ".join(missing) or "any sign of Qt: check it by hand"))
PY
fi
declare -A KIND=( [BRTHRHD-Client-Windows-Setup.exe]=windows-installer
                  [BRTHRHD-Client-Windows-Portable.zip]=windows-portable
                  [BRTHRHD-Client.flatpak]=linux-flatpak
                  [BRTHRHD-Client-macOS.dmg]=macos-dmg )
# the macOS version is discontinued (its last one is build 66). That one stays in the feed as it is, so that older copies
# still get to it: it says so in the launcher, and asks for no more updates
MAC=BRTHRHD-Client-macOS.dmg
if [ ! -f "$ART/$MAC" ]; then
    curl -fsSL "$RAW/latest.json?b=$BUILD" -o "$WORK/old.json"; curl -fsSL "$RAW/$MAC?b=$BUILD" -o "$ART/$MAC"
    want="$(python3 -c 'import json,sys; print(json.load(open(sys.argv[1]))["downloads"]["macos-dmg"]["sha256"])' "$WORK/old.json")"
    rm "$WORK/old.json"
    [ "$(sha256sum "$ART/$MAC" | cut -d' ' -f1)" = "$want" ] || { rm "$ART/$MAC"; echo "the last macOS version didn't download whole; try again" >&2; exit 1; }
fi
DOWNLOADS=""
for f in "${!KIND[@]}"; do
    [ -f "$ART/$f" ] || continue
    cp "$ART/$f" .
    sum="$(sha256sum "$f" | cut -d' ' -f1)"
    DOWNLOADS+="$(printf '"%s": {"url": "%s/%s", "sha256": "%s"},' "${KIND[$f]}" "$RAW" "$f" "$sum")"
    # the macOS launcher updates itself from the disk image (GitHub keeps files under 100 MB; the zip is bigger)
    [ "$f" != BRTHRHD-Client-macOS.dmg ] || DOWNLOADS+="$(printf '"macos-update": {"url": "%s/%s", "sha256": "%s"},' "$RAW" "$f" "$sum")"
done
[ -n "$DOWNLOADS" ] || { echo "no artifacts found in $ART" >&2; exit 1; }
python3 - "$BUILD" "$NOTES" "{${DOWNLOADS%,}}" "$WEB/tree/downloads" "$VERSION" > latest.json <<'PY'
import json, sys, datetime
build, notes, downloads, page, version = sys.argv[1:6]
print(json.dumps({
    "build": int(build),
    "version": version or "build %s" % build,
    "date": datetime.date.today().isoformat(),
    "notes": [l.strip() for l in open(notes) if l.strip()],
    "page": page,
    "downloads": json.loads(downloads),
}, indent=2))
PY
cat latest.json
git add -A
git -c user.name="${GIT_AUTHOR_NAME:-BRTHRHD release}" -c user.email="${GIT_AUTHOR_EMAIL:-noreply@example.invalid}" commit -q -m "Release build $BUILD"
# a single-commit branch, force-pushed: old installers don't pile up in the repository
git push -f "$REPO_URL" downloads
echo "Published build $BUILD. Launchers will offer it on their next check."

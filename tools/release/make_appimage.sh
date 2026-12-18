#!/usr/bin/env bash
# Builds "Albert Odyssey - Easy on the Eyes" as an AppImage on this PC (for the plasma PC).
#
#   bash tools/release/make_appimage.sh
#
# Builds the game first (python3 tools/recomp.py --build), then writes
# AlbertOdyssey-EasyOnTheEyes-<version>-x86_64.AppImage in the repository folder.
# Needs: your disc extracted to build/extract (README, "Building it yourself"), clang, cmake, ninja, SDL3, curl, strip.
#
# No disc, no files from it, no saves go in (checked below): on the first start the game asks for the player's own
# disc image (.cue) and checks it. But the PROGRAM contains the game's code translated from the disc, as in the
# other recomps: that is for you to weigh before you give the file to others.
# SDL3 is bundled; everything else comes from that system (as new as this one). Saves and settings there:
# ~/.local/share/AlbertOdysseyEyeComfort.
# In the Recomp AppImage Builder: leave "Build the game first" OFF (this script builds).
set -euo pipefail
cd "$(dirname "$0")/../.."
VERSION=$(tr -d '[:space:]' < VERSION)
OUT="AlbertOdyssey-EasyOnTheEyes-$VERSION-x86_64.AppImage"
EXE=build/recomp-build/saturn
APP=build/release/AppDir
DOC="$APP/usr/share/doc/albertodyssey-eyecomfort"

[ ! -e "$OUT" ] || { echo "$OUT already exists; move it away first." >&2; exit 1; }
[ -f build/extract/0 ] || { echo "The disc is not extracted yet: see README.md, Building it yourself." >&2; exit 1; }

echo "== Building the game"
mkdir -p build
python3 tools/recomp.py --build --no-vectors > build/build.log 2>&1 || { tail -30 build/build.log >&2; echo "Build FAILED (see build/build.log)" >&2; exit 1; }
tail -n 2 build/build.log
[ -x "$EXE" ] || { echo "No $EXE" >&2; exit 1; }

echo "== Staging"
rm -rf "$APP"
mkdir -p "$APP/usr/bin" "$APP/usr/lib" "$DOC/licenses"
cp "$EXE" "$APP/usr/bin/AlbertOdysseyRecomp"
strip --strip-unneeded "$APP/usr/bin/AlbertOdysseyRecomp"
SDL=$(ldd "$EXE" | awk '/libSDL3\.so/ {print $3}')
[ -n "$SDL" ] && [ -f "$SDL" ] || { echo "libSDL3 not found by ldd" >&2; exit 1; }
cp -L "$SDL" "$APP/usr/lib/libSDL3.so.0"
cp packaging/linux/AppRun "$APP/AppRun"
cp packaging/linux/albertodyssey-eyecomfort.desktop packaging/linux/albertodyssey-eyecomfort.svg "$APP/"
ln -s albertodyssey-eyecomfort.svg "$APP/.DirIcon"
cp README.md LICENSE "$DOC/"
cp saturnkit/LICENSE "$DOC/licenses/saturnkit-LICENSE.txt"
cp saturnkit/THIRD_PARTY.md "$DOC/licenses/saturnkit-THIRD_PARTY.md"
cp packaging/linux/SDL3-LICENSE.txt "$DOC/licenses/"
{
    echo "Albert Odyssey - Easy on the Eyes $VERSION (AppImage; no disc inside)"
    echo "source: $(git rev-parse --short HEAD)$(git diff --quiet || echo ' (dirty)')"
    echo "built:  $(date -u +%Y-%m-%dT%H:%M:%SZ) on $(uname -sm)"
} > "$DOC/BUILD-INFO.txt"
cat "$DOC/BUILD-INFO.txt"

# Nothing from the disc, no saves, states, logs or pictures; no path of this PC's user.
bad=$(find "$APP" -type f \( -iname '*.bin' -o -iname '*.cue' -o -iname '*.iso' -o -iname '*.sav' -o -iname '*.state' \
      -o -iname '*.log' -o -iname '*.aif' -o -iname '*.snf' -o -iname '*.gin' -o -iname '*.wav' -o -iname '*.png' \
      -o -iname '*.csv' -o -iname '*.before' -o -iname 'comfort.ini' \))
if [ -n "$bad" ]; then echo "Refusing: these must not be in the package:" >&2; echo "$bad" >&2; exit 1; fi
while IFS= read -r -d '' f; do
    while IFS= read -r -d '' d; do
        ! cmp -s "$f" "$d" || { echo "A file of the disc is in the package: $f" >&2; exit 1; }
    done < <(find build/extract -type f -size "$(stat -c %s "$f")c" -print0)
done < <(find "$APP" -type f -print0)
! grep -rqa "$HOME/" "$APP" || echo "Note: this PC's home folder is named inside the program ($HOME)."
chmod -R u+rwX,go+rX,go-w "$APP"
chmod 755 "$APP/AppRun" "$APP/usr/bin/AlbertOdysseyRecomp"

echo "== Packing"
# Pinned, checksum-verified appimagetool (the same as in the other recomps).
TOOLS=build/release/appimage-tools
mkdir -p "$TOOLS"
TOOL="$TOOLS/appimagetool-x86_64.AppImage"
SHA=ed4ce84f0d9caff66f50bcca6ff6f35aae54ce8135408b3fa33abfc3cb384eb0
if [ ! -f "$TOOL" ] || [ "$(sha256sum "$TOOL" | cut -d' ' -f1)" != "$SHA" ]; then
    curl -fL --retry 3 https://github.com/AppImage/appimagetool/releases/download/1.9.1/appimagetool-x86_64.AppImage -o "$TOOL.tmp"
    printf '%s  %s\n' "$SHA" "$TOOL.tmp" | sha256sum -c - >/dev/null
    mv "$TOOL.tmp" "$TOOL"
fi
chmod +x "$TOOL"
RUNTIME="$TOOLS/runtime-x86_64"
offset=$("$TOOL" --appimage-offset)
[[ "$offset" =~ ^[1-9][0-9]*$ ]] || { echo "appimagetool offset?" >&2; exit 1; }
head -c "$offset" "$TOOL" > "$RUNTIME"
ARCH=x86_64 "$TOOL" --appimage-extract-and-run --runtime-file "$RUNTIME" "$APP" "$OUT"
chmod +x "$OUT"
sha256sum "$OUT" | tee "$OUT.sha256"
echo
echo "Built $OUT"
echo "Contents:"; (cd "$APP" && find . \( -type f -o -type l \) | sort | sed 's/^/  /')

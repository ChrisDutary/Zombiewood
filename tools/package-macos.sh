#!/usr/bin/env bash
# Builds the macOS (Apple Silicon) release of Zombiewood: configures + builds the mac-release preset, runs ctest, and
# produces
#   Zombiewood-macOS-arm64-<version>.zip   (+ .sha256)   Zombiewood-macOS-arm64/{Zombiewood.app, readme.txt, ...}
#
# Same rules as tools/package.ps1 and tools/package-linux.sh: the package NEVER contains game data (the script fails if
# it finds any), nor paths of the machine that built it; it ships LICENSE.txt, licenses, readme.txt and README.md.
# The app is signed ad hoc with the hardened runtime and cmake/macos/zombiewood.entitlements (there is no Apple
# Developer ID, so it is not notarized; see docs/MACOS.md).
#
# Usage: tools/package-macos.sh [--clean] [--skip-build] [--skip-tests] [--dist-dir DIR] [--build-dir DIR]
#   --clean       delete the build directory first (true from-scratch build; needs network for vcpkg and FetchContent)
#   --skip-build  package what is already in the build directory
#   --skip-tests  do not run ctest
# Defaults: build dir = $HOME/zw/build/mac-release (the preset's binaryDir), dist dir = $HOME/zw/dist.
# Requirements: see docs/MACOS.md (Command Line Tools, cmake, ninja, pkg-config, VCPKG_ROOT).
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build_dir="$HOME/zw/build/mac-release"
dist_dir="$HOME/zw/dist"
clean=0; skip_build=0; skip_tests=0
while [ $# -gt 0 ]; do
  case "$1" in
    --clean) clean=1 ;;
    --skip-build) skip_build=1 ;;
    --skip-tests) skip_tests=1 ;;
    --dist-dir) dist_dir="$2"; shift ;;
    --build-dir) build_dir="$2"; shift ;;
    -h|--help) sed -n '2,16p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done
[ "$(uname -s)" = Darwin ] || { echo "this script runs on macOS" >&2; exit 1; }

version="$(tr -d '\r' < "$root/CMakeLists.txt" | sed -n 's/^project(zombiewood VERSION \([0-9.]*\).*/\1/p')"
[ -n "$version" ] || { echo "cannot read the version from CMakeLists.txt" >&2; exit 1; }
name="Zombiewood-macOS-arm64"
zipfile="$dist_dir/$name-$version.zip"
stage="$dist_dir/$name"
pkg_src="$root/tools/package"
entitlements="$root/cmake/macos/zombiewood.entitlements"

# ---- 1. Build ----
if [ "$skip_build" -eq 0 ]; then
  if [ "$clean" -eq 1 ] && [ -d "$build_dir" ]; then
    echo "== Deleting $build_dir"
    rm -rf "$build_dir"
  fi
  echo "== Configuring (preset mac-release)"
  (cd "$root" && cmake --preset mac-release -B "$build_dir")
  echo "== Building"
  cmake --build "$build_dir"
  if [ "$skip_tests" -eq 0 ]; then
    echo "== Tests (ctest)"
    # The tests write logs to <home>: keep them in the build tree, not in ~/Library/Application Support/Zombiewood.
    ZOMBIEWOOD_HOME="$build_dir/test-home" ctest --test-dir "$build_dir" --output-on-failure
  fi
fi
app_src="$build_dir/src/frontend/Zombiewood.app"
[ -x "$app_src/Contents/MacOS/Zombiewood" ] || { echo "missing $app_src (build first)" >&2; exit 1; }

# Refuse to wipe a staging folder someone played from (like the other scripts).
for u in data saves saves_backup zombiewood.json; do
  if [ -e "$stage/$u" ]; then
    echo "$stage contains user data ($u). Move it elsewhere or delete it by hand; it will not be overwritten." >&2
    exit 1
  fi
done
mkdir -p "$dist_dir"
rm -rf "$stage" "$zipfile" "$zipfile.sha256"
mkdir -p "$stage"

# ---- 2. The app bundle ----
echo "== Staging Zombiewood.app"
app="$stage/Zombiewood.app"
ditto "$app_src" "$app"
res="$app/Contents/Resources"
mkdir -p "$res/licenses"
cp "$root/LICENSE" "$res/LICENSE.txt"
vcpkg_share="$build_dir/vcpkg_installed/arm64-osx/share"
copy_license() {  # <name> <file...>: first existing file wins
  local n="$1"; shift
  for f in "$@"; do
    if [ -f "$f" ]; then cp "$f" "$res/licenses/$n.txt"; return; fi
  done
  echo "warning: no license file found for $n" >&2
}
copy_license sdl2 "$vcpkg_share/sdl2/copyright"
copy_license angle "$vcpkg_share/angle/copyright"
copy_license zlib "$vcpkg_share/zlib/copyright"
copy_license nlohmann-json "$vcpkg_share/nlohmann-json/copyright"
copy_license boost "$vcpkg_share/boost-icl/copyright" "$vcpkg_share/boost-variant/copyright"
copy_license imgui "$build_dir/_deps/imgui_src-src/LICENSE.txt"
copy_license dynarmic "$build_dir/_deps/dynarmic-src/LICENSE.txt" "$build_dir/_deps/dynarmic-src/LICENSE"
echo 'SDL_GameControllerDB (mdqinc) - zlib license: https://github.com/mdqinc/SDL_GameControllerDB/blob/master/LICENSE' \
  > "$res/licenses/gamecontrollerdb.txt"
[ -f "$res/gamecontrollerdb.txt" ] || cp "$pkg_src/gamecontrollerdb-macos.txt" "$res/gamecontrollerdb.txt"

# ---- 3. Documentation next to the app ----
sed "s/@VERSION@/$version/g" "$pkg_src/readme-macos.txt" > "$stage/readme.txt"
cp "$root/README.md" "$stage/README.md"
cp "$root/docs/MACOS.md" "$stage/MACOS.md"
cp "$root/LICENSE" "$stage/LICENSE.txt"

# ---- 4. Checks: no game data, no machine paths, only relative rpaths ----
bad="$(find "$stage" -type f \( -iname '*.apk' -o -iname '*.obb' -o -iname '*.mp4' -o -iname '*.bar' -o -iname '*.dex' \
        -o -iname '*.so' -o -iname 'libZombieWood*' -o -iname 'libgenerator*' \) -print)"
if [ -n "$bad" ]; then echo "The package contains game data or stray libraries:" >&2; echo "$bad" >&2; exit 1; fi
machos=("$app/Contents/MacOS/Zombiewood" "$app"/Contents/Frameworks/*.dylib)
for m in "${machos[@]}"; do
  if strings -a "$m" | grep -F -q -e "$HOME" -e "$root" -e "$build_dir"; then
    echo "$m contains a path of this machine ($HOME / build dir); the package would leak it" >&2; exit 1
  fi
  if otool -l "$m" | awk '/cmd LC_RPATH/{r=1} r&&/ path /{print $2; r=0}' | grep -v -e '^@executable_path' -e '^@loader_path' | grep -q .; then
    echo "$m has an absolute LC_RPATH:" >&2; otool -l "$m" | grep -A2 LC_RPATH >&2; exit 1
  fi
done

# ---- 5. Ad hoc signature, hardened runtime (inside out: dylibs first, then the app with its entitlements) ----
echo "== Signing (ad hoc, hardened runtime)"
for d in "$app"/Contents/Frameworks/*.dylib; do
  codesign --force --sign - --options runtime --timestamp=none "$d"
done
codesign --force --sign - --options runtime --timestamp=none --entitlements "$entitlements" "$app"
codesign --verify --strict --deep "$app"
codesign -d --entitlements - "$app" 2>/dev/null | grep -q 'com.apple.security.cs.allow-jit' \
  || { echo "the signature does not carry the allow-jit entitlement" >&2; exit 1; }

# ---- 6. Zip (ditto keeps the signature and permissions) + checksum ----
echo "== Zipping"
ditto -c -k --sequesterRsrc --keepParent "$stage" "$zipfile"
(cd "$dist_dir" && shasum -a 256 "$(basename "$zipfile")" > "$zipfile.sha256")

echo
echo "Folder   : $stage"
(cd "$stage" && find . -type f | sed 's|^\./|  |' | sort)
printf '%-9s: %s  (%s bytes)\n' "Package" "$zipfile" "$(stat -f %z "$zipfile")"
printf '%-9s: %s\n' "SHA-256" "$(cut -d' ' -f1 "$zipfile.sha256")"

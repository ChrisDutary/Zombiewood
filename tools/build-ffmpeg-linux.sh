#!/usr/bin/env bash
# Builds the minimal FFmpeg used by the Linux video player (src/frontend/video_linux.cpp) and installs it into a prefix.
#
# Only what the game's videos need (res/raw/*.mp4: H.264 video + AAC audio in an MP4 container): the mov demuxer, the
# h264 and aac decoders and parsers, the file protocol, libswscale and libswresample. No GPL or non-free parts, no
# external libraries, no programs: the result is LGPL-2.1-or-later shared libraries (libavformat, libavcodec,
# libavutil, libswscale, libswresample) that tools/package-linux.sh bundles next to the binary (dynamic linking, as the
# LGPL allows for an MIT program). The source tarball is pinned by SHA-256 and kept in <prefix>/src/, from where
# tools/package-linux.sh publishes it next to the packages (the LGPL source for each Linux release).
#
# Usage: tools/build-ffmpeg-linux.sh [--prefix DIR] [--jobs N]
#   Default prefix: $HOME/zw/ffmpeg/<version>. Does nothing if that prefix is already complete.
#   Then configure with -DZW_FFMPEG_ROOT=<prefix> (tools/package-linux.sh does it for you).
# Requirements: build-essential, nasm (x86 assembly; without it the H.264 decoder is several times slower), curl, xz.
set -euo pipefail

version="7.1.6"
sha256="d1406dea139dba8b99409d78222272fe25fe30cc5dad7e11c70874f45e4ed17f"  # signature checked with the FFmpeg release key FCF9 86EA 15E6 E293 A564 4F10 B432 2F04 D676 58D8
url="https://ffmpeg.org/releases/ffmpeg-$version.tar.xz"

prefix="$HOME/zw/ffmpeg/$version"
jobs="$(nproc 2>/dev/null || echo 4)"
while [ $# -gt 0 ]; do
  case "$1" in
    --prefix) prefix="$2"; shift ;;
    --jobs) jobs="$2"; shift ;;
    -h|--help) sed -n '2,14p' "${BASH_SOURCE[0]}"; exit 0 ;;
    *) echo "unknown argument: $1" >&2; exit 2 ;;
  esac
  shift
done

# Exactly these options; tools/package-linux.sh and licenses/ffmpeg.txt repeat them.
config=(
  --enable-shared --disable-static --enable-pic
  --disable-programs --disable-doc --disable-debug
  --disable-autodetect --disable-network
  --disable-avdevice --disable-avfilter
  --disable-everything
  --enable-protocol=file --enable-demuxer=mov
  --enable-decoder=h264 --enable-decoder=aac --enable-parser=h264 --enable-parser=aac
  --enable-swscale --enable-swresample
)

# Bumped when the layout of the prefix changes (2: keeps the source tarball in src/), so older prefixes are rebuilt.
layout=2
if [ "$(cat "$prefix/.zw-ffmpeg-ok" 2>/dev/null)" = "$layout" ]; then
  echo "FFmpeg $version already in $prefix"
  exit 0
fi
command -v nasm > /dev/null || { echo "nasm is missing (sudo apt install nasm)" >&2; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
echo "== Downloading FFmpeg $version"
curl -fL --retry 3 -o "$work/ffmpeg.tar.xz" "$url"
echo "$sha256  $work/ffmpeg.tar.xz" | sha256sum -c - > /dev/null \
  || { echo "SHA-256 mismatch for $url" >&2; exit 1; }
tar -C "$work" -xJf "$work/ffmpeg.tar.xz"
src="$work/ffmpeg-$version"

echo "== Configuring (LGPL, minimal)"
rm -rf "$prefix"
# The libraries embed their configure line (avcodec_configuration()): configure with a neutral prefix so they do not
# carry a path of the machine that built them, install into a staging folder and fix the pkg-config files.
neutral="/opt/zombiewood-ffmpeg"
(cd "$src" && ./configure --prefix="$neutral" "${config[@]}" > "$work/configure.log" 2>&1) \
  || { tail -30 "$work/configure.log" >&2; exit 1; }
grep -q "^License: LGPL version 2.1 or later" "$work/configure.log" \
  || { echo "FFmpeg did not configure as LGPL-2.1-or-later" >&2; grep '^License' "$work/configure.log" >&2; exit 1; }
echo "== Building ($jobs jobs)"
make -C "$src" -j"$jobs" > "$work/make.log" 2>&1 || { tail -30 "$work/make.log" >&2; exit 1; }
make -C "$src" install DESTDIR="$work/stage" > /dev/null
mkdir -p "$(dirname "$prefix")"
mv "$work/stage$neutral" "$prefix"
sed -i "s|$neutral|$prefix|g" "$prefix"/lib/pkgconfig/*.pc
# The exact source these libraries were built from (tools/package-linux.sh publishes it with the release).
mkdir -p "$prefix/src"
cp "$work/ffmpeg.tar.xz" "$prefix/src/ffmpeg-$version.tar.xz"
(cd "$prefix/src" && echo "$sha256  ffmpeg-$version.tar.xz" > "ffmpeg-$version.tar.xz.sha256")

# License and build information, shipped as licenses/ffmpeg.txt.
lic="$prefix/share/licenses/ffmpeg"
mkdir -p "$lic"
cp "$src/COPYING.LGPLv2.1" "$src/LICENSE.md" "$lic/"
{
  echo "FFmpeg $version - GNU Lesser General Public License, version 2.1 or later"
  echo
  echo "Zombiewood uses the FFmpeg libraries libavformat, libavcodec, libavutil, libswscale and libswresample"
  echo "(https://ffmpeg.org) to play the game's videos on Linux. They are unmodified, built without GPL or non-free"
  echo "components, and dynamically linked: they are the separate lib{avformat,avcodec,avutil,swscale,swresample}.so.*"
  echo "files in the lib/ folder, and you may replace them with your own compatible build."
  echo
  echo "Source code: ffmpeg-$version.tar.xz, published next to the Zombiewood Linux packages of each release on"
  echo "https://github.com/ChrisDutary/Zombiewood/releases (with ffmpeg-$version.tar.xz.sha256). It is the unmodified"
  echo "upstream tarball, also available from $url"
  echo "SHA-256 of that file: $sha256"
  echo "Built with tools/build-ffmpeg-linux.sh from the Zombiewood repository (https://github.com/ChrisDutary/Zombiewood):"
  echo "  ./configure --prefix=$neutral ${config[*]}"
  echo
  echo "------------------------------------------------------------------------------------------------------------"
  cat "$src/LICENSE.md"
  echo
  echo "------------------------------------------------------------------------------------------------------------"
  cat "$src/COPYING.LGPLv2.1"
} > "$lic/ffmpeg.txt"
echo "$layout" > "$prefix/.zw-ffmpeg-ok"
echo "FFmpeg $version installed in $prefix"
ls "$prefix/lib"

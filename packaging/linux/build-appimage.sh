#!/usr/bin/env bash
# Builds flight_unlimited and fu_res for a portable release and packs them into an
# AppImage: dist/flight_unlimited-<version>-linux-x86_64.AppImage.
#
#   packaging/linux/build-appimage.sh
#
# The result runs on any distribution whose glibc is at least as new as this
# machine's, so build on the oldest one you want to support (the release
# workflow uses Ubuntu 22.04, glibc 2.35).
#
# What makes the build portable:
# - SDL2 is built from source (the project's pinned release) even if the system
#   has one, and shipped inside the AppImage. SDL loads the display and sound
#   libraries (X11, Wayland, PulseAudio, PipeWire, ALSA) from the user's system
#   at run time, but only those whose headers were installed when it was built:
#   see the package list in .github/workflows/release.yml.
# - libstdc++ and libgcc are linked statically.
# - glibc is the one thing taken from the user's system.
#
# Environment:
#   VERSION            the version, in the file name too (default: git describe)
#   BUILD_DIR          the build tree (default: build-appimage)
#   REQUIRE_BACKENDS   1: fail if SDL was built without X11, Wayland,
#                      PulseAudio or ALSA (the release workflow sets it)
#   RUN_TESTS          1: run the unit tests on this build before packing
#   LINUXDEPLOY        a linuxdeploy AppImage to use instead of downloading it
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
here="$root/packaging/linux"
build="${BUILD_DIR:-$root/build-appimage}"
dist="$root/dist"
arch="$(uname -m)"
version="${VERSION:-$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo dev)}"
version="${version#v}"

if [ "$arch" != x86_64 ]; then
  echo "build-appimage.sh: only x86_64 is set up (this is $arch)" >&2
  exit 1
fi

tests=OFF
if [ "${RUN_TESTS:-0}" = 1 ]; then tests=ON; fi

echo "== building flight_unlimited $version"
cmake -S "$root" -B "$build" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_DISABLE_FIND_PACKAGE_SDL2=TRUE \
  -DCMAKE_EXE_LINKER_FLAGS="-static-libstdc++ -static-libgcc" \
  -DFUVIEW_VERSION="$version" \
  -DFUVIEW_BUILD_TESTS="$tests"
cmake --build "$build" -j "$(nproc)"
if [ "$tests" = ON ]; then
  ctest --test-dir "$build" --output-on-failure
fi

# The checks: no libstdc++ left to find on the user's system, and which of
# SDL's backends made it in.
if ldd "$build/bin/flight_unlimited" | grep -q 'libstdc++'; then
  echo "build-appimage.sh: flight_unlimited still needs libstdc++.so" >&2
  exit 1
fi
config="$(find "$build/_deps" -name SDL_config.h -path '*sdl2-build*' | head -1)"
missing=()
for backend in VIDEO_DRIVER_X11 VIDEO_DRIVER_WAYLAND AUDIO_DRIVER_PULSEAUDIO \
               AUDIO_DRIVER_ALSA AUDIO_DRIVER_PIPEWIRE; do
  if [ -n "$config" ] && grep -Eq "^#define SDL_$backend +1" "$config"; then
    echo "   SDL backend: $backend"
  else
    missing+=("$backend")
  fi
done
if [ "${#missing[@]}" -gt 0 ]; then
  echo "build-appimage.sh: SDL was built WITHOUT: ${missing[*]}" >&2
  echo "   (install the -dev packages listed in .github/workflows/release.yml)" >&2
  required=0
  for backend in "${missing[@]}"; do
    [ "$backend" = AUDIO_DRIVER_PIPEWIRE ] || required=1
  done
  if [ "${REQUIRE_BACKENDS:-0}" = 1 ] && [ "$required" = 1 ]; then exit 1; fi
fi
glibc="$(objdump -T "$build/bin/flight_unlimited" "$build/bin/fu_res" \
           "$build"/lib/libSDL2-2.0.so.0 2>/dev/null |
         grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1)"
echo "   needs glibc >= ${glibc#GLIBC_}"

# linuxdeploy lays out the AppDir, copies the shared libraries the programs
# need (SDL2; not glibc) and packs it. It only publishes a rolling
# "continuous" build.
tool="${LINUXDEPLOY:-$build/linuxdeploy-$arch.AppImage}"
if [ ! -x "$tool" ]; then
  echo "== fetching linuxdeploy"
  curl -fsSL -o "$tool" \
    "https://github.com/linuxdeploy/linuxdeploy/releases/download/continuous/linuxdeploy-$arch.AppImage"
  chmod +x "$tool"
fi

echo "== packing"
appdir="$build/AppDir"
rm -rf "$appdir"
mkdir -p "$dist" "$appdir/usr/share/doc/flight_unlimited"
# The licences of what is inside.
cp "$root/LICENSE" "$appdir/usr/share/doc/flight_unlimited/LICENSE"
cp "$root/src/flight/fonts/Devonshire-OFL.txt" "$appdir/usr/share/doc/flight_unlimited/LICENSE.devonshire"
for dep in sdl2 imgui glm gfx1993 abseil-cpp tinygltf; do
  for file in "$build/_deps/$dep-src"/LICENSE* "$build/_deps/$dep-src"/copying*; do
    [ -f "$file" ] && cp "$file" "$appdir/usr/share/doc/flight_unlimited/LICENSE.$dep"
  done
done
cd "$build"
# Run the tools unpacked: no FUSE needed (containers, CI).
export APPIMAGE_EXTRACT_AND_RUN=1
export LINUXDEPLOY_OUTPUT_VERSION="$version"
export LD_LIBRARY_PATH="$build/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
"$tool" --appdir "$appdir" \
  --executable "$build/bin/flight_unlimited" \
  --executable "$build/bin/fu_res" \
  --desktop-file "$here/flight_unlimited.desktop" \
  --icon-file "$here/flight_unlimited.svg" \
  --custom-apprun "$here/AppRun" \
  --output appimage
out="$dist/flight_unlimited-$version-linux-$arch.AppImage"
mv -f "$build"/flight_unlimited-*.AppImage "$out"
echo "== $out ($(du -h "$out" | cut -f1))"

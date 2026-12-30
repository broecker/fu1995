#!/usr/bin/env bash
# Builds flight_unlimited and fu_res for Windows and packs them into
# dist/flight_unlimited-<version>-windows-x86_64.zip.
#
#   packaging/windows/build-zip.sh
#
# Runs on Windows in MSYS2's UCRT64 shell (the release workflow lists its
# packages), and on Linux with GCC for Windows (see mingw-w64.cmake).
#
# SDL2 is built from source (the project's pinned release) and shipped as
# SDL2.dll. GCC's own libraries are linked statically.
#
# Environment:
#   VERSION            the version, in the file name too (default: git describe)
#   BUILD_DIR          the build tree (default: build-windows)
#   RUN_TESTS          1: run the unit tests on this build before packing
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
here="$root/packaging/windows"
build="${BUILD_DIR:-$root/build-windows}"
dist="$root/dist"
version="${VERSION:-$(git -C "$root" describe --tags --always --dirty 2>/dev/null || echo dev)}"
version="${version#v}"

target=(-DCMAKE_EXE_LINKER_FLAGS=-static)
objdump=objdump
if [ "$(uname -s)" = Linux ]; then
  target=(-DCMAKE_TOOLCHAIN_FILE="$here/mingw-w64.cmake")
  objdump=x86_64-w64-mingw32-objdump
elif [ "${MSYSTEM:-}" != UCRT64 ]; then
  echo "build-zip.sh: run it in MSYS2's UCRT64 shell" >&2
  exit 1
fi

tests=OFF
if [ "${RUN_TESTS:-0}" = 1 ]; then tests=ON; fi

echo "== building flight_unlimited $version"
cmake -G Ninja -S "$root" -B "$build" "${target[@]}" \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_DISABLE_FIND_PACKAGE_SDL2=TRUE \
  -DFUVIEW_VERSION="$version" \
  -DFUVIEW_BUILD_TESTS="$tests"
cmake --build "$build"
if [ "$tests" = ON ]; then
  ctest --test-dir "$build" --output-on-failure -j "$(nproc)"
fi

echo "== packing"
name="flight_unlimited-$version-windows-x86_64"
stage="$build/zip/$name"
rm -rf "$build/zip"
mkdir -p "$dist" "$stage/licenses"
cp "$build/bin/flight_unlimited.exe" "$build/bin/fu_res.exe" \
   "$build/bin/SDL2.dll" "$stage/"
strip="${objdump%objdump}strip"
"$strip" "$stage"/*.exe "$stage"/*.dll
sed 's/$/\r/' "$here/README.txt" > "$stage/README.txt"

# The check: nothing of GCC's left to find on the user's system.
for file in "$stage"/*.exe "$stage"/*.dll; do
  needs="$("$objdump" -p "$file" | sed -n 's/.*DLL Name: //p')"
  if grep -Eiq '^lib|^msys' <<< "$needs"; then
    echo "build-zip.sh: $(basename "$file") needs a DLL that isn't shipped:" >&2
    echo "$needs" >&2
    exit 1
  fi
done

# The licences of what is inside.
cp "$root/LICENSE" "$stage/licenses/LICENSE"
cp "$root/src/flight/fonts/Devonshire-OFL.txt" "$stage/licenses/LICENSE.devonshire"
for dep in sdl2 imgui glm gfx1993 abseil-cpp tinygltf; do
  for file in "$build/_deps/$dep-src"/LICENSE* "$build/_deps/$dep-src"/copying*; do
    if [ -f "$file" ]; then cp "$file" "$stage/licenses/LICENSE.$dep"; fi
  done
done
# The threads library that GCC's static libstdc++ brings along.
for file in "${MSYSTEM_PREFIX:-/none}/share/licenses/winpthreads/COPYING" \
            /usr/share/doc/mingw-w64-common/copyright; do
  if [ -f "$file" ]; then cp "$file" "$stage/licenses/LICENSE.mingw-w64"; fi
done

out="$dist/$name.zip"
rm -f "$out"
(cd "$build/zip" && cmake -E tar cf "$out" --format=zip "$name")
echo "== $out ($(du -h "$out" | cut -f1))"

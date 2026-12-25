#!/bin/bash
# Builds the DXVK that Sidecar.dll carries (cmake/dxvk-pin.json): the 32-bit
# d3d9.dll only, from the pinned tag, in WSL or Linux with meson, ninja,
# glslang and mingw-w64 (Homebrew's are found under /home/linuxbrew). Writes
# <out>/dxvk_d3d9.dll and DXVK-LICENSE.txt and checks the commit and, unless
# --any-hash is given, the SHA-256 against the pin. Pass the DLL to
# build-current.ps1 -DxvkDll (or SF4E_DXVK_DLL) to embed it.
# Usage: build-dxvk.sh <out dir> [--any-hash]
set -euo pipefail
OUT=${1:?out dir}; ANY=${2:-}
REPO=$(cd "$(dirname "$0")/../.." && pwd)
PIN=$REPO/cmake/dxvk-pin.json
field() { python3 -c "import json,sys; print(json.load(open(sys.argv[1]))[sys.argv[2]])" "$PIN" "$1"; }
TAG=$(field tag); COMMIT=$(field commit); SHA=$(field sha256)
export PATH=/home/linuxbrew/.linuxbrew/bin:$PATH
SRC=${DXVK_SRC:-$HOME/dxvk-src/$TAG}
[ -d "$SRC" ] || git clone -q --depth 1 --branch "$TAG" --recurse-submodules --shallow-submodules https://github.com/doitsujin/dxvk.git "$SRC"
[ "$(git -C "$SRC" rev-parse HEAD)" = "$COMMIT" ] || { echo "$SRC is not $TAG at $COMMIT" >&2; exit 1; }
rm -rf "$SRC/build32"
meson setup "$SRC/build32" "$SRC" --cross-file "$SRC/build-win32.txt" --buildtype release -Db_ndebug=true \
  -Denable_d3d8=false -Denable_d3d10=false -Denable_d3d11=false -Denable_dxgi=false -Denable_d3d9=true
ninja -C "$SRC/build32"
mkdir -p "$OUT"
# meson --strip does not strip the cross build.
i686-w64-mingw32-strip -o "$OUT/dxvk_d3d9.dll" "$(find "$SRC/build32" -name d3d9.dll | head -1)"
cp "$SRC/LICENSE" "$OUT/DXVK-LICENSE.txt"
GOT=$(sha256sum "$OUT/dxvk_d3d9.dll" | cut -d' ' -f1)
echo "$TAG $COMMIT $GOT"
if [ "$GOT" != "$SHA" ] && [ "$ANY" != --any-hash ]; then
  echo "SHA-256 $GOT is not the pinned $SHA (another toolchain?). Record the new one in cmake/dxvk-pin.json only after checking it in game." >&2
  exit 1
fi

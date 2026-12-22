#!/usr/bin/env bash
# Builds InfinityBlade.vpk. Needs VitaSDK (softfp build) with its packages, git, make, cmake.
#   ./build.sh            the version to play
#   ./build.sh dev        with the log file, the measures and the test player
# The folder's path must not contain spaces.
set -e
cd "$(dirname "$0")"; HERE=$(pwd)
[ -n "$VITASDK" ] || { echo "Set VITASDK first."; exit 1; }
case "$HERE" in *" "*) echo "Move this folder to a path without spaces."; exit 1;; esac
GEN=(); SDKBIN="$VITASDK/bin"
if command -v cygpath > /dev/null; then # MSYS2 on Windows
  HERE=$(cygpath -m "$HERE"); GEN=(-G "MSYS Makefiles"); SDKBIN="$(cygpath "$VITASDK")/bin"
fi
export PATH="$SDKBIN:$PATH"

B=deps/soloader-boilerplate
if [ ! -f $B/.ready ]; then
  rm -rf deps; mkdir deps
  git clone -q https://github.com/v-atamanenko/soloader-boilerplate.git $B
  git -C $B checkout -q 0a382f0ebce348c8cdc68f32fb5fa3186baddc38
  git -C $B config submodule.lib/falso_jni.url https://github.com/v-atamanenko/FalsoJNI.git
  git -C $B submodule --quiet update --init
  git -C $B/lib/vitagl apply "$HERE/patches/vitagl.patch"
  git -C $B/lib/falso_ndk apply "$HERE/patches/falso_ndk.patch"
  touch $B/.ready
fi
export CPATH="$HERE/$B/lib/vitagl/source"
[ -f $B/lib/vitagl/libvitaGL.a ] || make -C $B/lib/vitagl -j4 SOFTFP_ABI=1 TEST=1 LOG_ERRORS=1 HAVE_SHADER_CACHE=1

FINAL=ON; D=build
if [ "$1" = dev ]; then FINAL=OFF; D=build-dev; fi
cmake -S "$HERE" -B "$HERE/$D" "${GEN[@]}" -DCMAKE_BUILD_TYPE=Debug -DFINAL=$FINAL
cmake --build "$HERE/$D" -j 4
cp "$D/ib1_loader.vpk" "$D/InfinityBlade.vpk"
echo "Ready: $D/InfinityBlade.vpk"

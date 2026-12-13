#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# bash run.sh AOSP_INCLUDE_DIR
# AOSP_INCLUDE_DIR holds hardware/audio_effect.h, system/audio_effect.h and system/audio_effect-base.h
# (hardware/libhardware include_all and system/media audio include). No device, stock core or QEMU needed.
set -eu -o pipefail
here=$(cd "$(dirname "$0")" && pwd)
inc=$(realpath "${1:?AOSP include directory required}")
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
# The quoted include of audio.h resolves next to system/audio_effect.h, so overlay the stub there.
mkdir "$out/inc"
cp -r "$inc"/. "$out/inc"/
cp -r "$here/stub"/. "$out/inc"/
cc=${CC:-gcc}
"$cc" -std=gnu11 -O1 -g -fsanitize=address,undefined -w -I "$out/inc" -I "$here/.." \
    -include "$here/asset-fopen.h" -o "$out/test" "$here/legacy-model-test.c" "$here/../legacy_effect.c" \
    "$here/identity-core.c" -lpthread
ASAN_OPTIONS=detect_leaks=0 "$out/test"

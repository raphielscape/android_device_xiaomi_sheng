#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# bash run.sh  (no arguments; host compiler only)
set -eu -o pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
${CC:-gcc} -std=gnu11 -O1 -g -fsanitize=address,undefined -w -I "$here/.." -I "$here/../headphones" \
    -o "$out/test" "$here/pcm-stream-model-test.c" "$here/backend-mock.c" "$here/../pcm_stream.c"
ASAN_OPTIONS=detect_leaks=0 "$out/test"

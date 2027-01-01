#!/bin/sh
# Replace only the generated data in the disposable package, retaining
# the same Bitmap declaration, sorted lookup and decoder entry point.
set -eu
root=$(CDPATH= cd -- "$(dirname "$0")/.." && pwd)
target=${1:?Pass a disposable Boltmail source tree}
test "$(cd "$target/native" && pwd -P)" != "$(cd "$root/native" && pwd -P)"
header="$target/native/bitmaps.h"
clang -std=c17 -Wall -Wextra -Werror -I"$target/native" "$root/tools/compact-icons.c" -lz -o "$target/pack-icons"
{
    sed '/^static const uint8_t /,$d' "$header"
    "$target/pack-icons"
    sed -n '/^static inline const Bitmap /,$p' "$header"
} > "$header.tmp"
mv "$header.tmp" "$header"
rm "$target/pack-icons"

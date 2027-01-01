#!/bin/sh
# A private FreeType build is used only for the four bundled font files.
# Xft still uses the host's shared font stack for fallback scripts.
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")/.." && pwd)
target=${1:?Pass a disposable Boltmail source tree}
if [ "$target" != --prepare ]; then
    test -f "$target/package.blood"
    test "$(cd "$target" && pwd -P)" != "$(cd "$root" && pwd -P)"
    mkdir -p "$target/vendor"
fi
version=2.14.3
sha=36bc4f1cc413335368ee656c42afca65c5a3987e8768cc28cf11ba775e785a5f
base="$root/build/freetype-$version-$(uname -m)"
archive="$root/build/freetype-$version.tar.xz"
# Verified against Werner Lemberg's release signature, key fingerprint
# E30674707856409FF1948010BE6C3AAC63AD8E3F. Recheck on upgrades.
mkdir -p "$root/build"
if [ ! -f "$archive" ]; then
    curl -fsSL --proto '=https' "https://download.savannah.gnu.org/releases/freetype/freetype-$version.tar.xz" -o "$archive.tmp.$$"
    mv "$archive.tmp.$$" "$archive"
fi
printf '%s  %s\n' "$sha" "$archive" | sha256sum --check --status
# A restored library predates the new checkout. Match the build inputs,
# not the checkout's modification time.
recipe=$({
    sha256sum < "$0"
    clang --version
    ar --version | head -1
} | sha256sum)
if [ ! -s "$base/libbmfont.a" ] || [ ! -f "$base/include/ft2build.h" ] || [ ! -f "$base/recipe" ] ||
   [ "$(cat "$base/recipe")" != "$recipe" ]; then
    work=$(mktemp -d "$root/build/font-build.XXXXXXXX")
    trap 'rm -rf "$work"' EXIT
    tar -xf "$archive" --strip-components=1 -C "$work"
    (
        cd "$work"
        mkdir lean
        grep -E 'FT_USE_MODULE.*(autofit_module|tt_driver|cff_driver|psaux_module|psnames_module|pshinter_module|sfnt_module|ft_smooth_renderer)_class' \
            include/freetype/config/ftmodule.h > lean/bm-modules.h
        test "$(wc -l < lean/bm-modules.h)" = 8
        sed -E '/^#define (FT_CONFIG_OPTION_USE_(ZLIB|LZW)|TT_CONFIG_OPTION_(COLOR_LAYERS|SVG))$/d' \
            include/freetype/config/ftoption.h > lean/bm-options.h
        # Omit asynchronous unwind tables only for this private C font renderer.
        # Leave stack diagnostics in the app and network libraries unchanged.
        # The child sh expands its own positional arguments.
        # shellcheck disable=SC2016
        printf '%s\n' base/ftsystem base/ftdebug base/ftinit base/ftbase base/ftbitmap base/ftglyph base/ftmm base/ftbbox \
            autofit/autofit truetype/truetype sfnt/sfnt smooth/smooth cff/cff psaux/psaux pshinter/pshinter psnames/psnames |
        xargs -P "${JOBS:-6}" -n 1 sh -c '
            clang -Iinclude -Ilean -DFT2_BUILD_LIBRARY -DFT_CONFIG_MODULES_H="\"bm-modules.h\"" \
                -DFT_CONFIG_OPTIONS_H="\"bm-options.h\"" -Oz -fno-math-errno -fno-asynchronous-unwind-tables \
                -ffunction-sections \
                -fdata-sections -fPIC -fvisibility=hidden -c "src/$1.c" -o "lean/${1##*/}.o"
        ' font
        ar rcs lean/libbmfont.a lean/*.o
        {
            printf '%s\n\n' 'Portions of this software are copyright © 2026 The FreeType Project (https://freetype.org). All rights reserved.'
            cat docs/FTL.TXT
            sed -n '/Copyright 2000/,/^ \*\//p' src/base/fthash.c
        } > lean/FreeType-LICENSE
    )
    mkdir -p "$base/include"
    cp -R "$work/include/freetype" "$work/include/ft2build.h" "$base/include/"
    cp "$work/lean/FreeType-LICENSE" "$base/"
    cp "$work/lean/libbmfont.a" "$base/libbmfont.a.$$"
    mv "$base/libbmfont.a.$$" "$base/libbmfont.a"
    printf '%s\n' "$recipe" > "$base/recipe"
fi
if [ "$target" = --prepare ]; then exit 0; fi
# Keep the faces byte-for-byte identical. The Linux package already links
# zlib for HTTPS, so this adds no library to the runtime dependency set.
for face in "$target"/assets/fonts/*.otf "$target"/assets/fonts/*.ttf; do
    gzip -n -9 -c "$face" > "$face.gz"
done
cp "$base/libbmfont.a" "$base/FreeType-LICENSE" "$target/vendor/"
cp -R "$base/include" "$target/vendor/freetype2"
sed -i -e '/linux: Link {/a\            include_dirs: ["vendor/freetype2"]' \
       -e 's/"-I\/usr\/include\/freetype2"/"-DBM_GZIP_FONTS"/g' -e 's/"freetype"/"bmfont"/' "$target/package.blood"

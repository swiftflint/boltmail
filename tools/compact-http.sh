#!/bin/sh
# Prepare an isolated source copy for the Linux package or the HTTPS replay.
# libcurl ships inside the app. Security updates to the OS TLS, CA, HTTP/2
# and zlib packages continue to apply without replacing the executable.
set -eu
root=$(CDPATH='' cd -- "$(dirname "$0")/.." && pwd)
target=${1:?Pass a disposable Boltmail source tree}
if [ "$target" != --prepare ]; then
    test -f "$target/package.blood"
    test "$(cd "$target" && pwd -P)" != "$(cd "$root" && pwd -P)"
    mkdir -p "$target/vendor"
fi
version=8.24.0
sha=fc2186817a3966cc99567da5d7284bcd5ed0538d654a634f666ebeeeebe4b174
base="$root/build/curl-$version-$(uname -m)"
archive="$base.tar.xz"
# The pinned archive was verified against Daniel Stenberg's release signature
# 27EDEAF22F3ABCEB50DB9A125CC908FDB71E12C2. Verify again when upgrading.
mkdir -p "$root/build"
if [ ! -f "$archive" ]; then
    curl -fsSL --proto '=https' "https://curl.se/download/curl-$version.tar.xz" -o "$archive.tmp.$$"
    mv "$archive.tmp.$$" "$archive"
fi
printf '%s  %s\n' "$sha" "$archive" | sha256sum --check --status
test -r /etc/ssl/certs/ca-certificates.crt
pkg-config --exists libnghttp2 zlib
# curl 8.24 needs mbedTLS >= 3.2. Ubuntu 24.04 ships 2.28, so use its
# maintained OpenSSL backend there. The update verifier still uses mbedcrypto.
if pkg-config --atleast-version=3.2.0 mbedtls; then
    tls=mbedtls
    tls_libs='"mbedtls", "mbedx509"'
else
    pkg-config --exists openssl
    tls=openssl
    tls_libs='"ssl", "crypto"'
fi
base="$base-$tls"
echo "Building Boltmail with curl's $tls backend."
# A restored library predates the new checkout. Match the build inputs,
# not the checkout's modification time.
recipe=$({
    sha256sum < "$0"
    clang --version
    pkg-config --modversion "$tls" libnghttp2 zlib
} | sha256sum)
if [ ! -s "$base/libcurl.a" ] || [ ! -f "$base/recipe" ] ||
   [ "$(cat "$base/recipe")" != "$recipe" ]; then
    work=$(mktemp -d "$root/build/curl-build.XXXXXXXX")
    trap 'rm -rf "$work"' EXIT
    tar -xf "$archive" --strip-components=1 -C "$work"
    (
        cd "$work"
        export CC=clang CFLAGS="-Oz -ffunction-sections -fdata-sections"
        ./configure --enable-static --disable-shared --with-pic --with-"$tls" --with-nghttp2 \
    --with-zlib --without-brotli --without-zstd --without-libpsl --without-libidn2 \
    --without-libssh2 --disable-ftp --disable-file --disable-ipfs --disable-ldap \
    --disable-ldaps --disable-rtsp --disable-dict --disable-telnet --disable-tftp \
    --disable-pop3 --disable-imap --disable-smtp --disable-gopher --disable-mqtt \
    --disable-manual --disable-docs --disable-verbose --disable-cookies --disable-doh \
    --disable-unix-sockets --disable-aws --disable-httpsig --disable-digest-auth \
    --disable-kerberos-auth --disable-negotiate-auth --disable-mime --disable-form-api \
    --disable-alt-svc --disable-hsts --disable-websockets --disable-progress-meter \
    --without-nghttp3 --without-ngtcp2 --with-ca-bundle=/etc/ssl/certs/ca-certificates.crt \
    --without-ca-path > configure.log 2>&1 || { tail -25 configure.log >&2; exit 1; }
        make -s -j "${JOBS:-6}" -C lib > make.log 2>&1 || { tail -25 make.log >&2; exit 1; }
    )
    mkdir -p "$base"
    cp "$work/COPYING" "$base/curl-LICENSE"
    cp "$work/lib/.libs/libcurl.a" "$base/libcurl.a.$$"
    mv "$base/libcurl.a.$$" "$base/libcurl.a"
    printf '%s\n' "$recipe" > "$base/recipe"
fi
if [ "$target" = --prepare ]; then exit 0; fi
cp "$base/libcurl.a" "$target/vendor/libboltmail_http.a"
cp "$base/curl-LICENSE" "$target/vendor/curl-LICENSE"
sed -i '/linux: Link {/,/macos: Link {/ {
    s/c_flags: \[/c_flags: ["-DBM_LINKED_CURL", /
    s/libs: \[/libs: ["boltmail_http", '"$tls_libs"', "nghttp2", "z", /
    s/ld_flags: \[/ld_flags: ["-Lvendor", /
}' "$target/package.blood"

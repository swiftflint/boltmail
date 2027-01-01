#!/bin/sh
# Sourced by the two Mac entry points, from the project root.
prepare_macos() {
    if [ "$(uname -s)" != Darwin ] || [ "$(uname -m)" != arm64 ] || [ "$(sysctl -in sysctl.proc_translated 2>/dev/null || true)" = 1 ]; then
        echo "Run this from a native Terminal on an Apple Silicon Mac." >&2
        return 1
    fi
    if [ "$(sw_vers -productVersion | cut -d. -f1)" -lt 15 ]; then
        echo "Boltmail needs macOS 15 or later." >&2
        return 1
    fi
    if ! xcode-select -p >/dev/null 2>&1 || ! xcrun --find clang >/dev/null 2>&1; then
        echo "Install the command line tools with xcode-select --install and run this again." >&2
        return 1
    fi
    export PATH="$HOME/.blood/bin:/opt/homebrew/bin:$PATH"
    SDKROOT=$(xcrun --sdk macosx --show-sdk-path)
    export SDKROOT MACOSX_DEPLOYMENT_TARGET=15.0
    if [ ! -f /opt/homebrew/include/sodium.h ]; then
        mac_dependency "$1" libsodium
    fi
    if [ ! -f /opt/homebrew/include/sodium.h ]; then
        echo "Expected Homebrew libsodium under /opt/homebrew. Check brew --prefix libsodium." >&2
        return 1
    fi
    # Some releases of Apple Clang accept C23 but do not implement #embed.
    # Check the capability with an actual asset before the full build.
    if [ -z "${BLOOD_CC:-}" ]; then
        BLOOD_CC=$(xcrun --find clang)
        if ! can_embed "$BLOOD_CC"; then
            BLOOD_CC=/opt/homebrew/opt/llvm/bin/clang
            if ! can_embed "$BLOOD_CC"; then mac_dependency "$1" llvm; fi
        fi
    fi
    if ! can_embed "$BLOOD_CC"; then
        echo "Use a Clang with C23 #embed support. Try brew install llvm and unset BLOOD_CC." >&2
        return 1
    fi
    export BLOOD_CC
    if ! command -v blood >/dev/null 2>&1; then
        if [ "$1" = setup ]; then
            install_blood
        else
            echo "Install Blood 0.0.30 or run tools/run-macos.sh --setup." >&2
            return 1
        fi
    fi
}

mac_dependency() {
    if [ "$1" != setup ] || ! command -v brew >/dev/null 2>&1; then
        echo "Install $2 with brew install $2 (https://brew.sh) and run this again." >&2
        return 1
    fi
    brew install "$2"
}

can_embed() {
    printf '%s\n' 'static const unsigned char icon[] = {' '#embed "assets/boltmail.argb"' '};' |
        "$1" -x c -std=c23 -fsyntax-only - >/dev/null 2>&1
}

install_blood() (
    dir=$(mktemp -d "${TMPDIR:-/tmp}/boltmail-setup.XXXXXXXX")
    trap 'rm -rf "$dir"' EXIT
    cd "$dir"
    curl -fsSL --proto '=https' https://raw.githubusercontent.com/anomalyco/blood/v0.0.30/tools/install/install.sh -o install.sh
    printf '%s  install.sh\n' aa370ee4ec5204e7c76273840e27af55ca55a72f8171f29de323aae0ad6a2a6e | shasum -a 256 -c -
    sh install.sh --version 0.0.30
)

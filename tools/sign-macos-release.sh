#!/bin/bash
# CI only. No signing material is written to the checkout or the login keychain.
set -euo pipefail
set +x
umask 077
: "${APPLE_CERTIFICATE_BASE64:?Missing APPLE_CERTIFICATE_BASE64 in macos-signing}"
: "${APPLE_CERTIFICATE_PASSWORD:?Missing APPLE_CERTIFICATE_PASSWORD in macos-signing}"
certificate=$APPLE_CERTIFICATE_BASE64
password=$APPLE_CERTIFICATE_PASSWORD
unset APPLE_CERTIFICATE_BASE64 APPLE_CERTIFICATE_PASSWORD

cd "$(dirname "$0")/.."
app="$PWD/dist/Boltmail.app"
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/boltmail-identity.XXXXXXXX")
work=$(cd "$work" && pwd -P)
chain="$work/signing.keychain-db"
# Capture before create-keychain, which can itself change the search list.
original=()
security list-keychains -d user > "$work/search-list"
while IFS= read -r entry; do
    [[ -z "$entry" ]] || original+=("$entry")
done < <(sed -E 's/^[[:space:]]*"//;s/"[[:space:]]*$//' "$work/search-list")
clean() {
    if (( ${#original[@]} )); then
        security list-keychains -d user -s "${original[@]}" >/dev/null || true
    fi
    security delete-keychain "$chain" >/dev/null 2>&1 || true
    rm -rf "$work"
}
trap clean EXIT
trap 'exit 1' HUP INT TERM
printf '%s' "$certificate" | tr -d '[:space:]' | base64 --decode >"$work/signing.p12"
unset certificate
test -s "$work/signing.p12"
passphrase=$(openssl rand -hex 32)
security create-keychain -p "$passphrase" "$chain"
# Searching by fingerprint uses the user's search list even if codesign
# receives a keychain path. This runner only needs the release identity.
security list-keychains -d user -s "$chain"
security set-keychain-settings -lut 900 "$chain"
security unlock-keychain -p "$passphrase" "$chain"
security import "$work/signing.p12" -k "$chain" -f pkcs12 -P "$password" -x -T /usr/bin/codesign >/dev/null
unset password
rm -f "$work/signing.p12"
security set-key-partition-list -S apple-tool:,apple:,codesign: -s -k "$passphrase" "$chain" >/dev/null
unset passphrase

# Only a currently valid Developer ID Application identity with its private
# key is eligible. Refuse ambiguous exports instead of taking the first row.
signer=$(security find-identity -v -p codesigning |
    awk '/"Developer ID Application: / {print $2}')
if [[ ! $signer =~ ^[[:xdigit:]]{40}$ ]]; then
    echo "Expected exactly one valid Developer ID Application certificate and private key in the .p12." >&2
    exit 1
fi

sign_component() {
    codesign --force --sign "$signer" --identifier "$1" \
        --options runtime --timestamp "$2"
    codesign --verify --strict "-R=identifier \"$1\" and anchor apple generic and certificate leaf = H\"$signer\"" "$2"
}

id=com.boltmail.desktop
if [[ ${1:-} == --dmg ]]; then
    image="$PWD/build/releases/Boltmail-macos-arm64.dmg"
    codesign --force --sign "$signer" --identifier "$id.dmg" --timestamp "$image"
    codesign --verify --strict "-R=identifier \"$id.dmg\" and anchor apple generic and certificate leaf = H\"$signer\"" "$image"
    exit 0
fi
lib="$app/Contents/Frameworks/libsodium.dylib"
helper="$app/Contents/Helpers/BoltmailIntelligence"
if [[ -f $lib ]]; then sign_component "$id.sodium" "$lib"; fi
if [[ -f $helper ]]; then sign_component "$id.intelligence" "$helper"; fi
sign_component "$id" "$app"
codesign --verify --deep --strict "$app"
echo "Verified Developer ID signatures for the Mac application and nested code."

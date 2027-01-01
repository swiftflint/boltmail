#!/bin/bash
# The app is submitted in a temporary ZIP. The signed installer is submitted
# directly, after packaging the same stapled app used by the updater.
set -euo pipefail
set +x
umask 077
: "${APPLE_API_KEY_BASE64:?Missing APPLE_API_KEY_BASE64 in macos-signing}"
: "${APPLE_API_KEY_ID:?Missing APPLE_API_KEY_ID in macos-signing}"
key=$APPLE_API_KEY_BASE64
key_id=$APPLE_API_KEY_ID
issuer=${APPLE_API_ISSUER_ID:-}
unset APPLE_API_KEY_BASE64 APPLE_API_KEY_ID APPLE_API_ISSUER_ID
cd "$(dirname "$0")/.."
item="$PWD/dist/Boltmail.app"
work=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/boltmail-notary.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
trap 'exit 1' HUP INT TERM

printf '%s' "$key" | tr -d '[:space:]' | base64 --decode >"$work/key.p8"
unset key
test -s "$work/key.p8"
openssl pkey -in "$work/key.p8" -passin pass: -noout
auth=(--key "$work/key.p8" --key-id "$key_id")
# Xcode 26 accepts an individual key only when --issuer is absent.
if [[ -n $issuer ]]; then auth+=(--issuer "$issuer"); fi

if [[ ${1:-} == --dmg ]]; then
    item="$PWD/build/releases/Boltmail-macos-arm64.dmg"
    submission="$item"
else
    submission="$work/submission.zip"
    ditto -c -k --keepParent "$item" "$submission"
fi
result="$work/result.json"
status=0
xcrun notarytool submit "$submission" "${auth[@]}" \
    --wait --timeout 90m --output-format json >"$result" || status=$?
id=$(jq -r '.id // empty' "$result" 2>/dev/null || true)
if [[ $id =~ ^[[:xdigit:]-]{36}$ ]]; then echo "Apple submission $id"; fi
if [[ $status != 0 || ! $id =~ ^[[:xdigit:]-]{36}$ ]] ||
    ! jq -es 'length == 1 and .[0].status == "Accepted"' "$result" >/dev/null; then
    echo "Apple did not accept the notarization submission." >&2
    if [[ $id =~ ^[[:xdigit:]-]{36}$ ]]; then
        xcrun notarytool log "$id" "${auth[@]}" |
            jq -r '.issues[]? | [.severity, .path, .message] | @tsv' >&2 || true
    fi
    exit 1
fi
rm -f "$work/key.p8"

# A newly accepted ticket may take a moment to reach the stapling service.
for delay in 0 5 15 30; do
    if (( delay )); then sleep "$delay"; fi
    if xcrun stapler staple "$item"; then
        xcrun stapler validate "$item"
        exit 0
    fi
done
echo "Apple accepted the submission but the ticket could not be stapled." >&2
exit 1

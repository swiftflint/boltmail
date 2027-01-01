#!/bin/bash
# Linux exercises the Apple command boundary with disposable exports. The
# macOS release runner verifies the actual signed and stapled application.
set -euo pipefail
umask 077
cd "$(dirname "$0")/.."
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
export RUNNER_TEMP="$root/runner temp" TRACE="$root/trace"
app="$root/dist/Boltmail.app"
mkdir -p "$root/build/releases"
export IMAGE="$root/build/releases/Boltmail-macos-arm64.dmg"
printf 'test disk image' > "$IMAGE"
mkdir -p "$RUNNER_TEMP" "$root/bin" "$root/tools" \
    "$app/Contents/Frameworks" "$app/Contents/Helpers"
touch "$app/Contents/Frameworks/libsodium.dylib" "$app/Contents/Helpers/BoltmailIntelligence"
cp tools/{sign-macos-release,notarize-macos}.sh "$root/tools/"
cd "$root"
openssl req -x509 -nodes -days 1 -newkey rsa:2048 -subj '/CN=Disposable signing test' \
    -keyout key.pem -out new.pem 2>/dev/null
openssl pkcs12 -export -in new.pem -inkey key.pem -out test.p12 -passout 'pass:disposable pass'
openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:prime256v1 -out test.p8
export EXPECTED=0123456789ABCDEF0123456789ABCDEF01234567
export REQUEST=12345678-0000-0000-0000-000000000001
cat >bin/security <<'SH'
#!/bin/bash
set -eu
test -z "${APPLE_CERTIFICATE_BASE64:-}${APPLE_CERTIFICATE_PASSWORD:-}"
case "$1" in
    list-keychains)
        test "$2 $3" = "-d user"
        if [[ $# == 3 ]]; then
            echo '    "/Users/Runner Account/login.keychain-db"'
        elif [[ $5 == "/Users/Runner Account/login.keychain-db" ]]; then
            rm -f "$TRACE.active"
        else
            [[ $4 == -s && $5 == "$RUNNER_TEMP"/boltmail-identity.*/signing.keychain-db ]]
            touch "$TRACE.active"
        fi
        ;;
    import)
        test "$3" = -k
        test "$5 $6 $7" = "-f pkcs12 -P"
        test "$9 ${10} ${11}" = "-x -T /usr/bin/codesign"
        openssl pkcs12 -in "$2" -passin "pass:$8" -noout
        ;;
    find-identity)
        test "$2 $3 $4" = "-v -p codesigning"
        test -f "$TRACE.active"
        echo '  1) 1234567890123456789012345678901234567890 "Apple Development: Test"'
        if [[ ${CASE:-} != missing ]]; then
            echo "  2) $EXPECTED \"Developer ID Application: Example (ABCDEF1234)\""
        fi
        if [[ ${CASE:-} == multiple ]]; then
            echo "  3) $EXPECTED \"Developer ID Application: Other (1234567890)\""
        fi
        ;;
    create-keychain|set-keychain-settings|unlock-keychain|set-key-partition-list|delete-keychain)
        [[ ${!#} == "$RUNNER_TEMP"/boltmail-identity.*/signing.keychain-db ]] ;;
    *) exit 2 ;;
esac
printf '%s\n' "$1" >>"$TRACE"
SH
cat >bin/codesign <<'SH'
#!/bin/bash
set -eu
test -z "${APPLE_CERTIFICATE_BASE64:-}${APPLE_CERTIFICATE_PASSWORD:-}"
test -z "$(find "$RUNNER_TEMP" -name '*.p12')"
if [[ $1 == --force ]]; then
    test -f "$TRACE.active"
    [[ $2 == --sign && $3 == "$EXPECTED" && $4 == --identifier && $5 == com.boltmail.desktop* ]]
    if [[ $5 == com.boltmail.desktop.dmg ]]; then
        test "$6" = --timestamp
        test "$7" = "$IMAGE"
    else
        test "$6 $7 $8" = "--options runtime --timestamp"
    fi
    printf 'sign %s\n' "$5" >>"$TRACE"
else
    test "$1" = --verify
    printf '%s\n' "$*" >>"$TRACE"
fi
if [[ ${CASE:-} == sign-fail ]]; then exit 6; fi
SH
cat >bin/ditto <<'SH'
#!/bin/bash
set -eu
test "$1 $2 $3" = "-c -k --keepParent"
test "$4" = "$PWD/dist/Boltmail.app"
[[ $5 == "$RUNNER_TEMP"/boltmail-notary.*/submission.zip ]]
touch "$5"
SH
cat >bin/xcrun <<'SH'
#!/bin/bash
set -eu
test -z "${APPLE_API_KEY_BASE64:-}${APPLE_API_KEY_ID:-}${APPLE_API_ISSUER_ID:-}"
printf '%s\n' "$2" >>"$TRACE"
case "$1 $2" in
    'notarytool submit'|'notarytool log')
        test "$4" = --key
        cmp "$5" test.p8
        test "$6 $7" = "--key-id TEST123456"
        if [[ ${CASE:-} == individual ]]; then
            test "$8" = --wait
        else
            test "$8 $9" = "--issuer test-issuer"
        fi
        if [[ $2 == log ]]; then
            test "$3" = "$REQUEST"
            echo '{"issues":[{"severity":"error","message":"Test rejection"}]}'
            exit 0
        fi
        test -f "$3"
        if [[ ${CASE:-} == dmg ]]; then test "$3" = "$IMAGE"; fi
        [[ $* == *' --wait --timeout 90m --output-format json' ]]
        case ${CASE:-} in
            invalid) echo "{\"id\":\"$REQUEST\",\"status\":\"Invalid\"}" ;;
            pending) echo '{"status":"In Progress"}' ;;
            broken) echo 'not JSON' ;;
            incomplete) echo '{"status":"Accepted"}' ;;
            timeout) exit 1 ;;
            *) echo "{\"id\":\"$REQUEST\",\"status\":\"Accepted\"}" ;;
        esac ;;
    'stapler staple'|'stapler validate')
        test -z "$(find "$RUNNER_TEMP" -name '*.p8')"
        if [[ ${CASE:-} == dmg ]]; then
            test "$3" = "$IMAGE"
        else
            test "$3" = "$PWD/dist/Boltmail.app"
        fi
        if [[ ${CASE:-} == "$2" ]]; then exit 1; fi
        if [[ ${CASE:-} == retry && $2 == staple && ! -f $TRACE.retried ]]; then
            touch "$TRACE.retried"
            exit 1
        fi ;;
    *) exit 2 ;;
esac
SH
printf '#!/bin/sh\nexit 0\n' >bin/sleep
chmod +x bin/*
export PATH="$root/bin:$PATH"

check_script() {
    local script=$1 expect=$2 actual=success
    : >"$TRACE"
    shift 2
    bash "tools/$script.sh" "$@" >"$root/log" 2>&1 || actual=failure
    if [[ $actual != "$expect" ]]; then
        echo "Unexpected $actual in $script for ${CASE:-default}" >&2
        exit 1
    fi
    test -z "$(ls -A "$RUNNER_TEMP")"
    test ! -e "$TRACE.active"
    ! grep -Eq 'disposable pass|PRIVATE KEY|TEST123456|test-issuer' "$root/log" || exit 1
}

unset APPLE_CERTIFICATE_BASE64 APPLE_CERTIFICATE_PASSWORD APPLE_API_KEY_BASE64 APPLE_API_KEY_ID APPLE_API_ISSUER_ID
check_script sign-macos-release failure
export APPLE_CERTIFICATE_BASE64 APPLE_CERTIFICATE_PASSWORD
APPLE_CERTIFICATE_BASE64=$(base64 <test.p12)
APPLE_CERTIFICATE_PASSWORD=incorrect
check_script sign-macos-release failure
test "$(tail -1 "$TRACE")" = delete-keychain
APPLE_CERTIFICATE_PASSWORD='disposable pass'
for mode in missing multiple sign-fail; do
    CASE=$mode check_script sign-macos-release failure
    test "$(tail -1 "$TRACE")" = delete-keychain
done
check_script sign-macos-release success
test "$(grep '^sign ' "$TRACE")" = "$(printf 'sign com.boltmail.desktop%s\n' .sodium .intelligence '')"
grep -q -- '--verify --deep --strict' "$TRACE"
test "$(tail -1 "$TRACE")" = delete-keychain
check_script sign-macos-release success --dmg
test "$(grep '^sign ' "$TRACE")" = "sign com.boltmail.desktop.dmg"
unset APPLE_CERTIFICATE_BASE64 APPLE_CERTIFICATE_PASSWORD

check_script notarize-macos failure
export APPLE_API_KEY_BASE64 APPLE_API_KEY_ID=TEST123456 APPLE_API_ISSUER_ID=test-issuer
APPLE_API_KEY_BASE64=$(base64 <test.p8)
for mode in invalid pending broken incomplete timeout; do
    CASE=$mode check_script notarize-macos failure
    if [[ $mode == invalid ]]; then grep -q 'Test rejection' "$root/log"; fi
    if grep -q staple "$TRACE"; then exit 1; fi
done
for mode in validate staple; do CASE=$mode check_script notarize-macos failure; done
CASE=retry check_script notarize-macos success
test "$(grep -c ^staple "$TRACE")" = 2
check_script notarize-macos success
test "$(cat "$TRACE")" = "$(printf 'submit\nstaple\nvalidate')"
CASE=dmg check_script notarize-macos success --dmg
test "$(cat "$TRACE")" = "$(printf 'submit\nstaple\nvalidate')"
CASE=invalid check_script notarize-macos failure --dmg
if grep -q staple "$TRACE"; then exit 1; fi
unset APPLE_API_ISSUER_ID
CASE=individual check_script notarize-macos success
test "$(tail -1 "$TRACE")" = validate
echo 'Developer ID signing, individual and team keys, notarization, stapling and cleanup passed.'

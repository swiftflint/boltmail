#!/bin/sh
# Sourced by the local macOS packager. Never add a trust root, relax a
# Keychain ACL, or change the search list, login keychain or its password.
boltmail_id=com.boltmail.desktop
local_signer='Boltmail Local Development'

local_identity() {
    # -v excludes local self-signed certificates. The full list can repeat
    # a valid identity. Match the complete label and deduplicate by fingerprint.
    security find-identity -p codesigning | awk -F '"' -v label="$local_signer" '
        $2 == label && $0 !~ /CSSMERR_TP_CERT_(EXPIRED|REVOKED|NOT_VALID_YET)/ {
            split($1, parts, " ")
            id = parts[2]
            if (length(id) == 40 && id ~ /^[[:xdigit:]]+$/ && !seen[id]++) print id
        }'
}

make_local_identity() (
    set -eu
    umask 077
    dir=$(mktemp -d "${TMPDIR:-/tmp}/boltmail-signing.XXXXXXXX")
    trap 'rm -rf "$dir"' EXIT
    trap 'exit 1' HUP INT TERM
    cat > "$dir/profile" <<EOF
[req]
distinguished_name = subject
prompt = no
x509_extensions = signing
[subject]
CN = $local_signer
[signing]
basicConstraints = critical,CA:false
keyUsage = critical,digitalSignature
extendedKeyUsage = critical,codeSigning
EOF
    /usr/bin/openssl req -new -x509 -newkey rsa:3072 -nodes -days 3650 \
        -config "$dir/profile" -keyout "$dir/key.pem" -out "$dir/cert.pem" 2>"$dir/openssl.log" ||
        { echo "Unable to generate a local Boltmail signing identity." >&2; exit 1; }
    cat "$dir/cert.pem" "$dir/key.pem" >"$dir/identity.pem"
    # The private key becomes non-extractable. Only codesign is preauthorized.
    security import "$dir/identity.pem" -f pemseq -x -T /usr/bin/codesign
)

select_boltmail_identity() {
    signing_identity=${BOLTMAIL_SIGN_IDENTITY:-}
    local_fingerprint=
    if [ -n "$signing_identity" ]; then return; fi
    local_fingerprint=$(local_identity)
    if [ -z "$local_fingerprint" ] && [ "$1" = setup ]; then
        echo "Creating the Boltmail Local Development signing identity in your user Keychain."
        make_local_identity
        local_fingerprint=$(local_identity)
        if [ -z "$local_fingerprint" ]; then
            echo "Local signing identity unavailable. Set BOLTMAIL_SIGN_IDENTITY to your signing certificate." >&2
            exit 1
        fi
    fi
    case "$local_fingerprint" in
        "") signing_identity=-
            echo "Ad hoc build. Run ./tools/run-macos.sh --setup once for stable Keychain access across builds." >&2 ;;
        *[!0-9A-Fa-f]*) echo "Multiple local identities found. Set BOLTMAIL_SIGN_IDENTITY to the one to reuse." >&2; exit 1 ;;
        *) signing_identity=$local_fingerprint ;;
    esac
}

sign_boltmail() {
    codesign --force --timestamp=none --sign "$signing_identity" --identifier "$1" "$2"
}

verify_boltmail() {
    codesign --verify --deep --strict "$1" || return 1
    requirement="identifier \"$boltmail_id\""
    if [ -n "$local_fingerprint" ]; then
        requirement="$requirement and certificate leaf = H\"$local_fingerprint\""
    fi
    codesign --verify -R="$requirement" "$1"
}

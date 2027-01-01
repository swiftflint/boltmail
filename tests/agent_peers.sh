#!/usr/bin/env bash
# Process ancestry checks for macOS and Linux using isolated stand-in clients.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
compiler=( "${CC:-clang}" -std=c23 -D_GNU_SOURCE -Inative )
"${compiler[@]}" tests/agent_peer.c -o "$work/peer"
"${compiler[@]}" tests/client.c -o "$work/client"
export HOME="$work" PATH="$work/bin:$PATH" XDG_DATA_HOME="$work/data"
server="$work/.codex/packages/app-server-daemon/current/bin"
mkdir -p "$server" "$work/bin" "$work/other"
cp "$work/peer" "$server/codex"
cp "$work/peer" "$work/codex"
"$work/peer" "$server/codex" "$work/codex"
if [[ $(uname -s) == Darwin ]]; then
    bundled=/Applications/ChatGPT.app/Contents/Resources/codex-cli/CodexCLI.app/Contents/MacOS/codex
    if [[ -x $bundled ]]; then
        "$work/peer" "$bundled" "$work/codex"
    fi
fi
cp "$work/client" "$work/bin/node"
for name in claude codex agy grok prime-agent pi; do
    paired="$work/bin/$name"
    other="$work/other/$name"
    cp "$work/client" "$paired"
    cp "$work/client" "$other"
    BOLTMAIL_MCP_KEY=fixture OPENAI_API_KEY=fixture "$work/peer" setup "$name" REGISTER
    grep -qx 'boltmail-abcdefgh' "$work/registration"
    grep -qx -- '--mcp' "$work/registration"
    if [[ $name == pi ]]; then
        grep -qx 'BOLTMAIL_PI_REGISTRATION=abcdefghijklmnopqrstuvwxyz0123456789ABCDEFG' "$work/registration"
        grep -qx -- '--pi-registration' "$work/registration"
    else
        grep -qx -- '--registration=abcdefghijklmnopqrstuv' "$work/registration"
    fi
    "$work/peer" setup "$name" REMOVE
    grep -qx 'remove' "$work/registration"
    grep -qx 'boltmail-abcdefgh' "$work/registration"
    verify=("$work/peer" verify "$paired" "$other")
    "$paired" relay "${verify[@]}"
    node "$paired" relay "${verify[@]}"
    node "$paired" relay "$other" relay "$work/peer" verify "$paired" "$work/unregistered"
done
node "$work/bin/pi" relay "$work/other/codex" relay "$work/peer" reject "$work/bin/pi"

prime="$work/share/prime-agent"
mkdir -p "$prime"
cp "$work/client" "$prime/prime-agent"
"$prime/prime-agent" relay "$work/peer" verify "$work/bin/prime-agent" "$work/bin/claude"

root="$work/.pi/agent"
release="$root/install/releases/1.7.0/node_modules/.bin"
runtime="$XDG_DATA_HOME/pi-node/current/bin"
mkdir -p "$root/bin" "$release" "$runtime" "$work/links"
cp "$work/client" "$root/bin/pi"
ln -s "$root/bin/pi" "$work/links/pi"
echo 1.7.0 >"$root/install/current-version"
cp "$work/client" "$release/pi"
cp "$work/client" "$runtime/node"
for js in "$work/bin/node" "$runtime/node"; do
    "$js" "$release/pi" relay "$work/peer" verify "$work/links/pi" "$work/bin/pi"
    (exec -a pi "$js" "" relay "$work/peer" retitled "$work/links/pi" "$work/bin/claude")
done
echo '..' >"$root/install/current-version"
node "$release/pi" relay "$work/peer" reject "$work/links/pi"

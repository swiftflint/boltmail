#!/usr/bin/env bash
# Standalone native regression tests for Linux. No credentials or display needed.
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
compiler=( "${CC:-clang}" -std=c23 -D_GNU_SOURCE -pthread -Inative )
"${compiler[@]}" tests/account_channels.c native/{photo,system,agents,private,attachments,download}.c \
    -o "$work/channels" -lsodium -ldl
"$work/channels"
"${compiler[@]}" tests/calendar_slots.c -o "$work/calendar-slots" -lsodium
"$work/calendar-slots"
bash tests/agent_peers.sh
"${compiler[@]}" tests/haptics.c -o "$work/haptics"
"$work/haptics"
"${compiler[@]}" tests/live_resize.c -o "$work/live-resize"
"$work/live-resize"
"${compiler[@]}" tests/emblem.c native/photo.c -O2 -ldl -lm -o "$work/emblem"
"${compiler[@]}" tests/sound_queue.c -o "$work/sound-queue"
"$work/sound-queue"
if [[ -f $("${CC:-clang}" -print-file-name=libasound.so.2) ]]; then
    "${compiler[@]}" tests/sounds.c -ldl -o "$work/sounds"
    printf 'pcm.!default { type file slave.pcm { type null } file "%s" format raw }\n' "$work/out.raw" >"$work/audio.conf"
    env -u PULSE_SERVER -u XDG_RUNTIME_DIR ALSA_CONFIG_PATH="$work/audio.conf" "$work/sounds" "$work/out.raw"
fi
"$work/emblem"

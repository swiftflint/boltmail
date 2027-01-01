#!/bin/sh
# Stage-local optimization. Use only a temporary offline demo and an empty
# first-run profile. No real account data enters the compiler profile.
set -eu

if [ "${1:-}" = --replay ]; then
    test "${BM_STAGE:-}" = "$PWD/replay" && test -x ./replay/train || exit 2
    export HOME="$PWD/replay/home" BOLTMAIL_HOME="$PWD/replay/home/profile"
    export XDG_CONFIG_HOME="$HOME" XDG_CACHE_HOME="$HOME/cache" BOLTMAIL_SCALE=2
    unset DBUS_SESSION_BUS_ADDRESS GOOGLE_CLIENT_ID GOOGLE_CLIENT_SECRET XDG_RUNTIME_DIR
    export LLVM_PROFILE_FILE="$PWD/replay/traces/ui-%p.profraw"
    mkdir -p "$BOLTMAIL_HOME"
    run_scene() {
        keys=$1
        shift
        ./replay/train "$@" &
        pid=$!
        trap 'kill "$pid" 2>/dev/null || true' EXIT
        win=$(timeout 8 xdotool search --onlyvisible --sync --name '^Boltmail$' | head -1)
        test -n "$win"
        xdotool windowfocus "$win"
        sleep 0.26
        for key in $keys; do
            if [ "$key" = event-card ]; then
                # The week grid spans 312..1128 logical pixels at 2×.
                # Aim three quarters across today's 14:30 demo review
                # to avoid the overlapping delivery on its left.
                day=$(date +%w)
                x=$((2 * (312 + 816 * (4 * day + 3) / 28)))
                xdotool mousemove --window "$win" "$x" 1258 click 1
            else
                xdotool key "$key"
            fi
            sleep 0.12
        done
        xdotool key ctrl+q
        wait "$pid"
        trap - EXIT
    }
    run_scene "Return Escape" --dark
    run_scene "Down Return Escape" --demo --dark
    run_scene "ctrl+2 ctrl+1 n Escape ctrl+comma Escape" --demo --full-inbox --light
    run_scene "event-card Return Down Escape Escape" --demo --dark --calendar
    exit 0
fi

# This mode must run from an isolated packaging stage.
test -d vendor && test -f package.blood && test -n "${1:-}" && test ! -e replay || exit 2
compiler=${BLOOD_CC:-$(command -v clang)}
case "$compiler" in /*) ;; *) compiler=$(command -v "$compiler") ;; esac
version=$("$compiler" -dumpversion | cut -d. -f1)
profdata=$(command -v "llvm-profdata-$version" || command -v llvm-profdata) || exit 2
resource=${BOLTMAIL_LLVM_RESOURCE_DIR:-$("$compiler" -print-resource-dir)}
test -r "$resource/lib/linux/libclang_rt.profile-$(uname -m).a" || exit 2
for tool in xvfb-run Xvfb xdotool timeout xauth; do command -v "$tool" >/dev/null || exit 2; done
test "$version" -ge 19 || exit 2

mkdir -m 700 replay
mkdir replay/traces
export BM_COMPILER="$compiler" BM_RESOURCE="$resource" BM_STAGE="$PWD/replay"
# The desktop build controls link order. Keep the package manifest portable
# and pass these LLD options only to the Linux release link.
cat > replay/train-clang <<'CC'
#!/bin/sh
set -eu
case " $* " in
    *" -c "*) exec "$BM_COMPILER" -mllvm -pgo-temporal-instrumentation -Wno-unused-command-line-argument "$@" ;;
    *" -v "*|*" --version "*) exec "$BM_COMPILER" "$@" ;;
    *) exec "$BM_COMPILER" -resource-dir "$BM_RESOURCE" "$@" -Wl,-mllvm,-pgo-temporal-instrumentation ;;
esac
CC
cat > replay/pack-clang <<'CC'
#!/bin/sh
set -eu
case " $* " in
    *" -c "*|*" -E "*|*" -v "*|*" --version "*) exec "$BM_COMPILER" "$@" ;;
    *) exec "$BM_COMPILER" "$@" -Wl,--icf=safe,--symbol-ordering-file="$BM_STAGE/desktop.order",--no-warn-symbol-ordering ;;
esac
CC
chmod 700 replay/train-clang replay/pack-clang
export BLOOD_CC="$PWD/replay/train-clang"
blood build --release --strip-blame --opt z --lto full --pgo generate="$PWD/replay/traces" -o replay/train
timeout 35 xvfb-run -a -s '-screen 0 2560x1640x24 -nolisten tcp' sh "$0" --replay
"$profdata" merge -o replay/desktop.profdata replay/traces/*.profraw
"$profdata" order replay/desktop.profdata -o replay/desktop.order
test -s replay/desktop.order
export BLOOD_CC="$PWD/replay/pack-clang"
blood build --release --strip-blame --opt z --lto full --pgo use="$PWD/replay/desktop.profdata" -o "$1"

#!/usr/bin/env bash
# nano-ppcc test runner.
#
#   host  : interpret the SSA IR (no ppc64le toolchain needed) and compare
#           main's return value against the expected value in each test.
#   qemu  : assemble the emitted ppc64le ELFv2 assembly with a ppc64le
#           cross toolchain and run under qemu-ppc64le (best-effort).
#
set -u
BIN="${1:-./ppcc}"
MODE="${2:-host}"
DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
TESTS="$DIR/tests"

fail=0
for t in "$TESTS"/*.pp; do
    name="$(basename "$t")"
    exp="$(grep '^# expected:' "$t" | head -1 | sed 's/^# expected:[[:space:]]*//')"
    [ -z "$exp" ] && { echo "SKIP $name (no # expected:)"; continue; }

    case "$MODE" in
        host)
            out="$("$BIN" "$t" -o /dev/null 2>&1)"
            got="$(printf '%s\n' "$out" | sed -n 's/.*interpreter: main returns \([0-9-]*\).*/\1/p')"
            ;;
        qemu)
            "$BIN" "$t" -o "$TESTS/${name%.pp}.s" >/dev/null 2>&1 || { echo "FAIL $name (compile)"; fail=1; continue; }
            if command -v ppc64le-linux-gnu-as >/dev/null 2>&1 && command -v qemu-ppc64le >/dev/null 2>&1; then
                ppc64le-linux-gnu-as "$TESTS/${name%.pp}.s" -o "$TESTS/${name%.pp}.o" || { echo "FAIL $name (assemble)"; fail=1; continue; }
                ppc64le-linux-gnu-gcc -static "$TESTS/${name%.pp}.o" -o "$TESTS/${name%.pp}" || { echo "FAIL $name (link)"; fail=1; continue; }
                qemu-ppc64le "$TESTS/${name%.pp}"; got=$?
            else
                echo "SKIP $name (no ppc64le toolchain/qemu)"; continue
            fi
            ;;
    esac

    if [ "$got" = "$exp" ]; then
        echo "PASS $name (got $got)"
    else
        echo "FAIL $name (got $got, expected $exp)"
        fail=1
    fi
done
[ $fail -eq 0 ] && echo "ALL TESTS PASSED" || echo "SOME TESTS FAILED"
exit $fail

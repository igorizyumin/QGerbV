#!/bin/sh
#
# No-crash regression tests for file-triggerable memory-safety bugs.
#
# The 2026-12 code review found crashes, hangs and denial-of-service
# conditions that a crafted input file could trigger in gerbv: out of
# bounds aperture indices, unvalidated aperture-macro point counts,
# drill-parser buffer overruns, unbounded loops and unbounded memory
# growth.  Every fixture listed in safety.list (under inputs/safety/) is
# a minimal trigger for one of those bugs.
#
# This suite runs each fixture headless under a timeout and asserts that
# QGerbV
#   - exits with status 0,
#   - does not die on a signal,
#   - does not exceed the per-fixture timeout, and
#   - logs the expected diagnostic on stderr, where the fix added one
#     (so a fixture that silently stops exercising the fixed code path
#     is noticed too).
# A crash, a hang or a missing diagnostic fails the test.
#
# Unlike run_tests.sh there are no golden images: the assertion is
# "does not crash", not "renders identically".  Bugs that cannot be
# triggered from a file alone (GUI-merge / library-API only) are not
# listed; see the header of safety.list.
#
# Usage:
#   run_safety_tests.sh [-h|--help] [testname ...]
#
# Environment:
#   GERBV                 QGerbV executable (required unless one is found
#                         next to the current directory, like run_tests.sh)
#   INDIR                 input directory (default: <script dir>/inputs)
#   OUTDIR                scratch directory (default: ./outputs/safety,
#                         i.e. inside the build tree when run via CTest)
#   GERBV_SAFETY_TIMEOUT  per-fixture timeout in seconds (default: 30;
#                         0 disables it)

set -e

usage() {
cat <<EOF
$0 -- Run the gerbv safety (no-crash) regression fixtures

$0 -h|--help
$0 [testname1 [testname2 ...]]

Runs every fixture listed in safety.list headless through QGerbV under a
timeout and checks that it exits 0 without dying on a signal, and (where
the wave-1 fix added one) logs the expected diagnostic.  Meant to run
from a build directory; CTest sets GERBV and the working directory up
automatically.  When no timeout(1) is available the fixtures run
without a timeout (a warning is printed once).

Environment:
  GERBV                 QGerbV executable
  INDIR                 input directory (default: <script dir>/inputs)
  OUTDIR                scratch directory (default: ./outputs/safety)
  GERBV_SAFETY_TIMEOUT  per-fixture timeout in seconds (default: 30)
EOF
}

names=""
for arg in "$@" ; do
    case "$arg" in
        -h|--help)
            usage
            exit 0
            ;;
        -*)
            echo "unknown option: $arg" >&2
            exit 1
            ;;
        *)
            names="${names} ${arg} "
            ;;
    esac
done

# The gerbv executable: same discovery as run_tests.sh (CTest always sets
# GERBV; for direct invocations look for a binary next to the current
# directory, because the suite is meant to run from a build directory).
if test "x${GERBV:-}" = "x" ; then
    for _candidate in ../qt/Debug/QGerbV ../qt/QGerbV ; do
        if test -x "${_candidate}" ; then
            GERBV=${_candidate}
            break
        fi
    done
    if test "x${GERBV:-}" = "x" ; then
        echo "ERROR: GERBV is not set and no QGerbV binary was found near $(pwd)." >&2
        echo "       Run the suite from a build directory or set GERBV=/path/to/QGerbV." >&2
        exit 1
    fi
fi

srcdir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
INDIR=${INDIR:-${srcdir}/inputs}
OUTDIR=${OUTDIR:-outputs/safety}
LIST=${srcdir}/safety.list
timeout_secs=${GERBV_SAFETY_TIMEOUT:-30}

mkdir -p "${OUTDIR}"

if command -v timeout >/dev/null 2>&1 ; then
    HAVE_TIMEOUT=yes
else
    HAVE_TIMEOUT=no
    if test "x${timeout_secs}" != "x0" ; then
        echo "Note: timeout(1) not available; fixtures run without a timeout." >&2
    fi
fi

if test ! -f "${LIST}" ; then
    echo "ERROR: safety fixture list ${LIST} does not exist" >&2
    exit 1
fi

pass=0
fail=0
skip=0
tot=0

echo "----------------------------------------------------------------------"
echo "safety fixtures: ${LIST}"
echo "QGerbV:          ${GERBV}"
echo "timeout:         ${timeout_secs}s"
echo "----------------------------------------------------------------------"

while IFS= read -r line || test -n "${line}" ; do
    case "$line" in
        ''|'#'*) continue ;;
    esac
    name=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$1); print $1}')
    file=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$2); print $2}')
    format=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$3); print $3}')
    expect=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$4); print $4}')
    requires=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$5); print $5}')

    if test -n "$names" ; then
        case "$names" in
            *" ${name} "*) ;;
            *) continue ;;
        esac
    fi

    tot=$((tot + 1))
    echo "Safety test: $name ($file)"

    if test -n "$requires" -a ! -e "$requires" ; then
        echo "  SKIPPED: required file $requires does not exist"
        skip=$((skip + 1))
        continue
    fi

    input="${INDIR}/${file}"
    if test ! -f "$input" ; then
        echo "  SKIPPED: missing input $input"
        skip=$((skip + 1))
        continue
    fi

    outfile="${OUTDIR}/${name}.${format}"
    errfile="${OUTDIR}/${name}.err"
    stdoutfile="${OUTDIR}/${name}.out"
    rm -f "$outfile" "$errfile" "$stdoutfile"

    echo "  ${GERBV} --export=${format} -o ${outfile} ${input}"
    rc=0
    if test "x$HAVE_TIMEOUT" = "xyes" -a "x${timeout_secs}" != "x0" ; then
        timeout "$timeout_secs" "$GERBV" --export="$format" -o "$outfile" "$input" \
            >"$stdoutfile" 2>"$errfile" || rc=$?
    else
        "$GERBV" --export="$format" -o "$outfile" "$input" \
            >"$stdoutfile" 2>"$errfile" || rc=$?
    fi

    # timeout(1) exits 124 when it kills the command for exceeding the
    # timeout; a command killed by signal N yields 128+N.  Exit statuses
    # above 192 cannot be signals here and are reported as plain failures
    # (export errors wrap around to values like 255).
    if test $rc -eq 124 ; then
        echo "  FAILED: timed out after ${timeout_secs}s (hang regression?)"
        fail=$((fail + 1))
        continue
    fi
    if test $rc -ge 129 -a $rc -le 192 ; then
        echo "  FAILED: died on signal $((rc - 128)) (crash regression?)"
        fail=$((fail + 1))
        continue
    fi
    if test $rc -ne 0 ; then
        echo "  FAILED: exited with status $rc"
        sed -n '1,10p' "$errfile" | sed 's/^/    /'
        fail=$((fail + 1))
        continue
    fi
    if test -n "$expect" ; then
        if ! grep -q -- "$expect" "$errfile" ; then
            echo "  FAILED: expected diagnostic \"$expect\" not found on stderr"
            sed -n '1,10p' "$errfile" | sed 's/^/    /'
            fail=$((fail + 1))
            continue
        fi
    fi
    echo "  PASS"
    pass=$((pass + 1))
done < "${LIST}"

echo "----------------------------------------------------------------------"
echo "Passed $pass, failed $fail, skipped $skip out of $tot safety tests."

if test $skip -ne 0 ; then
    echo "Note: $skip fixture(s) were skipped; skips are not counted as failures."
fi

test $fail -eq 0
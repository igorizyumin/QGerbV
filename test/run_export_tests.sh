#!/bin/sh
#
# Characterization tests for gerbv's non-PNG export formats.
#
# Each line of exports.list names a test, the export format, the input
# files (relative to inputs/) and optional extra gerbv arguments. The test
# runs gerbv headless with -x <format> and compares the result byte for
# byte with golden_export/. These exports are deterministic, so exact
# comparison is appropriate here (the PNG suite compares Cairo output
# instead, which varies with the Cairo version).  PDF is the one
# exception: cairo embeds the creation timestamp inside a FlateDecode
# object stream (line-based timestamp stripping cannot see it) and the
# compressed bytes track the cairo/zlib build, so the pdf test runs the
# export and structure-checks the result instead of byte-comparing it.
#
# Usage:
#   run_export_tests.sh [-h|--help] [-r|--regen] [testname ...]
#
# Environment:
#   GERBV      gerbv executable (required)
#   INDIR      input directory (default: <script dir>/inputs)
#   GOLDENDIR  golden directory (default: <script dir>/golden_export)
#   OUTDIR     scratch directory (default: ./outputs, i.e. inside the build
#              tree when run via CTest)

srcdir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if test "x$1" = "x-h" -o "x$1" = "x--help" ; then
    sed -n '2,24p' "$0"
    exit 0
fi

regen=no
names=""
for arg in "$@" ; do
    case "$arg" in
        -r|--regen) regen=yes ;;
        *) names="${names} ${arg} " ;;
    esac
done

if test -z "${GERBV:-}" ; then
    echo "ERROR: GERBV must point to the gerbv executable" >&2
    exit 1
fi

INDIR=${INDIR:-${srcdir}/inputs}
GOLDENDIR=${GOLDENDIR:-${srcdir}/golden_export}
OUTDIR=${OUTDIR:-outputs}
LIST=${srcdir}/exports.list

mkdir -p "${OUTDIR}" "${GOLDENDIR}"

# Cairo embeds environment metadata in PS output: creation/modification
# timestamps and the %%Creator: cairo X.Y.Z version line, which track the
# cairo build that produced the file rather than the export itself.  Strip
# those lines there.  (PDF timestamps live inside compressed streams and
# cannot be stripped line-wise; the pdf format never reaches this function
# -- see the file header.)  Every other export is deterministic and
# compared byte for byte.
cmp_normalized()
{
    # The rs274x export embeds "G04 gerbv version <git describe> *", which
    # changes with every commit; neutralize it on both sides.
    sed -e 's|^G04 gerbv version.*$|G04 *|' "$1" > "${OUTDIR}/.cmp_fa"
    sed -e 's|^G04 gerbv version.*$|G04 *|' "$2" > "${OUTDIR}/.cmp_fb"
    case "$3" in
        ps)
            sed -e '/^%%CreationDate:/d' -e '/^%%ModDate:/d' -e '/^%%Creator:/d' "${OUTDIR}/.cmp_fa" > "${OUTDIR}/.cmp_a"
            sed -e '/^%%CreationDate:/d' -e '/^%%ModDate:/d' -e '/^%%Creator:/d' "${OUTDIR}/.cmp_fb" > "${OUTDIR}/.cmp_b" ;;
        *)
            cp "${OUTDIR}/.cmp_fa" "${OUTDIR}/.cmp_a"
            cp "${OUTDIR}/.cmp_fb" "${OUTDIR}/.cmp_b" ;;
    esac
    cmp -s "${OUTDIR}/.cmp_a" "${OUTDIR}/.cmp_b"
}

pass=0
fail=0
skip=0
tot=0

while IFS= read -r line || test -n "${line}" ; do
    case "$line" in
        ''|'#'*) continue ;;
    esac
    name=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$1); print $1}')
    format=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$2); print $2}')
    files=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$3); print $3}')
    extra=$(echo "$line" | awk 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$4); print $4}')

    if test -n "$names" ; then
        case "$names" in
            *" ${name} "*) ;;
            *) continue ;;
        esac
    fi

    tot=$((tot + 1))
    echo "Export test: $name ($format)"

    missing=no
    path_files=""
    for f in $files ; do
        if test ! -f "${INDIR}/${f}" ; then
            echo "  ERROR: missing input ${INDIR}/${f}"
            missing=yes
        else
            path_files="${path_files} ${INDIR}/${f}"
        fi
    done
    if test "$missing" = "yes" ; then
        echo "  SKIPPED: missing inputs"
        skip=$((skip + 1))
        continue
    fi

    extra_resolved=$(echo "$extra" | sed "s|inputs/|${INDIR}/|g")

    if test "x$format" = "xpdf" ; then
        # PDF is structure-checked, not byte-compared (see header), so its
        # golden is not required to exist; --regen still refreshes the
        # golden file as a human-inspectable reference snapshot.
        if test "x$regen" = "xyes" ; then
            target="${GOLDENDIR}/${name}.${format}"
        else
            target="${OUTDIR}/${name}.${format}"
        fi
    elif test "x$regen" = "xyes" ; then
        target="${GOLDENDIR}/${name}.${format}"
    else
        target="${OUTDIR}/${name}.${format}"
        if test ! -f "${GOLDENDIR}/${name}.${format}" ; then
            echo "  SKIPPED: no golden for ${name}"
            skip=$((skip + 1))
            continue
        fi
    fi

    if ! ${GERBV} -x "${format}" -o "${target}" ${extra_resolved} ${path_files} ; then
        echo "  FAILED: gerbv exited nonzero"
        fail=$((fail + 1))
        continue
    fi

    if test "x$regen" = "xyes" ; then
        echo "  Regenerated"
        pass=$((pass + 1))
        continue
    fi

    if test "x$format" = "xpdf" ; then
        # Structure check in place of the byte comparison: the export must
        # have produced a non-empty, well-formed PDF document.
        pdf_ok=yes
        if test ! -s "${target}" ; then
            pdf_ok=no
        elif test "x$(head -c 5 "${target}")" != "x%PDF-" ; then
            pdf_ok=no
        elif ! tail -c 16 "${target}" | grep -q '%%EOF' ; then
            pdf_ok=no
        fi
        if test "x$pdf_ok" = "xyes" ; then
            echo "  PASS (structure-checked; pdf bytes are not stable across timestamps/cairo builds)"
            pass=$((pass + 1))
        else
            echo "  FAILED: output is not a structurally sane PDF"
            fail=$((fail + 1))
        fi
        continue
    fi

    if cmp_normalized "${target}" "${GOLDENDIR}/${name}.${format}" "${format}" ; then
        echo "  PASS"
        pass=$((pass + 1))
    else
        echo "  FAILED: differs from golden"
        # The normalized pair is still in OUTDIR; show the actual
        # difference so CI logs are self-diagnosing without artifacts.
        diff -u "${OUTDIR}/.cmp_a" "${OUTDIR}/.cmp_b" | head -40
        fail=$((fail + 1))
    fi
done < "${LIST}"

echo "----------------------------------------------------------------------"
echo "Passed $pass, failed $fail, skipped $skip out of $tot export tests."
test "$fail" -eq 0
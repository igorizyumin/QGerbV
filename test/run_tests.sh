#!/bin/sh
#
# $Id$
#
# Copyright (c) 2003, 2004, 2005, 2006, 2007 Dan McMahill

#  This program is free software; you can redistribute it and/or
#  modify it under the terms of the GNU General Public License
#  as published by the Free Software Foundation; either version 2
#  of the License, or (at your option) any later version.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program; if not, see
#  <https://www.gnu.org/licenses/>.
#
# This code was derived from code written by Dan McMahill as part of the
# latex-mk testsuite.  The original code was covered by a BSD license
# but the copyright holder is releasing the version for gerbv under the GPL.

set -e

magic_test_skip=${GERBV_MAGIC_TEST_SKIP:-no}

if test "x${magic_test_skip}" = "xyes" ; then
	cat << EOF

The environment variable GERBV_MAGIC_TEST_SKIP is set to yes.
This causes the testsuite to skip all tests and report no errors.
This is used for certain debugging *only*.  The primary use is to 
allow testing of the 'distcheck' target without including the effects
of the testsuite. The reason this is useful is that due to minor differences
in cairo versions and perhaps roundoff in different CPU's, the testsuite
may falsely report failures on some systems.  These reported failures
prevent using 'distcheck' for verifying the rest of the build system.

EOF

	exit 0
fi

regen=no
golden_explicit=no

usage() {
cat <<EOF

NOTE: The suite runs gerbv (QGerbV) headless over the entries of
tests.list and compares the exported PNG files against golden/.  It is
meant to run from a build directory (or with GERBV set) so that all
generated artifacts stay out of the source tree; CTest sets this up
automatically.

$0 -- Run gerbv regression tests

$0 -h|--help
$0 [-g | --golden dir] [-r|--regen] [testname1 [testname2[ ...]]]

OVERVIEW

The $0 script is used both for running the gerbv regression testsuite
as well as maintaining it.  The way the test suite works is a number
of different layouts are exported to portable network graphics (PNG)
files.  The resulting PNG files are then compared on a pixel by pixel
basis to a set of reference PNG files.

Current versions of gerbv use cairo for rendering.  Besides the
ability to render to the screen, cairo can render to PNG files.  Since
the same rendering engine is used for screen and PNG rendering and the
parser is common, verification via PNG files is fairly accurate.

Reference images live in golden/; a test whose rendering depends on the
platform (e.g. PnP text labels) may instead have its reference in
golden-<os>/, which takes precedence when present.

OPTIONS

-g | --golden <dir>    :  Specifies that <dir> should be used for the
                          reference files.

-v | --valgrind        :  Specifies that valgrind should check gerbv.

LIMITATIONS

The GUI interface is not checked via the regression testsuite.
However, the RS274-X and drill file parsers along with the rendering
can be considered the core of the program.


EOF
}

show_sep() {
    echo "----------------------------------------------------------------------"
}

all_tests=""
while test -n "$1"
  do
  case "$1"
      in
      
      -h|--help)
	  usage
	  exit 0
	  ;;
      
      -g|--golden)
	# set the 'golden' directory.
	  REFDIR="$2"
	  golden_explicit=yes
	  shift 2
	  ;;
      
      -r|--regen)
	# regenerate the 'golden' output files.  Use this with caution.
	# In particular, all differences should be noted and understood.
	  regen=yes
	  shift
	  ;;

      -v|--valgrind)
	  valgrind=yes
	  shift
	  ;;

      -*)
	  echo "unknown option: $1"
	  exit 1
	  ;;
      
      *)
	  break
	  ;;
      
  esac
done

all_tests="$*"

# Source directory: defaults to the directory containing this script, so
# the suite can run from a build directory without writing into the tree.
srcdir=${srcdir:-$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)}

# The gerbv executable.  CTest always sets GERBV to the freshly built
# QGerbV binary; for direct invocations look for one next to the current
# directory (the suite is meant to run from a build directory) and fail
# with a clear message when there is none.
if test "x${GERBV:-}" = "x" ; then
    if test "X$valgrind" = "Xyes" ; then
        echo "ERROR: valgrind mode requires GERBV to be set to a valgrind" >&2
        echo "       wrapper around QGerbV, e.g.:" >&2
        echo "       GERBV=\"valgrind --leak-check=full --error-exitcode=1 \\" >&2
        echo "             --suppressions=${srcdir}/gerbv.supp /path/to/QGerbV\" $0 -v" >&2
        exit 1
    fi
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
GERBV_DEFAULT_FLAGS=${GERBV_DEFAULT_FLAGS:---export=png --window=640x480}

# Detect ImageMagick version and set command syntax.
# IMv7 merged "convert" into "magick" and uses "magick <subcommand>"
# for all other tools.  This also avoids the Windows convert.exe collision.
if command -v magick >/dev/null 2>&1; then
    _IM="magick "
    _IM_CONVERT="magick"
else
    _IM=""
    _IM_CONVERT="convert"
fi

# various ImageMagick tools
IM_ANIMATE=${IM_ANIMATE:-${_IM}animate}
IM_COMPARE=${IM_COMPARE:-${_IM}compare}
IM_COMPOSITE=${IM_COMPOSITE:-${_IM}composite}
IM_CONVERT=${IM_CONVERT:-${_IM_CONVERT}}
IM_DISPLAY=${IM_DISPLAY:-${_IM}display}
IM_MONTAGE=${IM_MONTAGE:-${_IM}montage}

# golden directories
INDIR=${INDIR:-${srcdir}/inputs}
OUTDIR=outputs
REFDIR=${REFDIR:-${srcdir}/golden}
# Platform-specific golden overlay.  Tests whose rendering depends on the
# platform font stack (PnP text labels: CoreText on macOS vs
# FreeType/fontconfig elsewhere) keep their reference in golden-<os>/
# (e.g. golden-linux/example_pick_and_place_LED.png); it takes precedence
# over golden/ when present and no explicit -g was given.  Generate it
# with: run_tests.sh --regen -g golden-<os> <testname>  (the CI jobs
# "regen-goldens" / "regen-goldens-windows" do this on workflow_dispatch).
# uname -s embeds the NT build number under MSYS2 (MINGW64_NT-10.0-xxxxx),
# which would make the overlay directory drift with every runner image;
# map to stable platform keys instead.
case $(uname -s) in
    Linux*)  _os=linux ;;
    Darwin*) _os=darwin ;;
    MINGW*|MSYS*|CYGWIN*) _os=windows ;;
    *)       _os=$(uname -s | tr 'A-Z' 'a-z') ;;
esac
OS_REFDIR="${srcdir}/golden-${_os}"
ERRDIR=mismatch
# Files generated by the "!" (execute-only) tests.list entries.  Always
# build-local: unlike OUTDIR it must not follow --regen into the source
# golden directory, and the source inputs/ directory is only read from.
GENINCDIR=outputs/generated

# some system tools
AWK=${AWK:-awk}

# the list of tests to run
TESTLIST=${srcdir}/tests.list

if test "X$regen" = "Xyes" ; then
    OUTDIR="${REFDIR}"
fi

# create output directory
if test ! -d $OUTDIR ; then
    mkdir -p $OUTDIR
    if test $? -ne 0 ; then
	echo "Failed to create output directory ${OUTDIR}"
	exit 1
    fi
fi

if test -z "$all_tests" ; then
    if test ! -f ${TESTLIST} ; then
	echo "ERROR: ($0)  Test list $TESTLIST does not exist"
	exit 1
    fi
    all_tests=`${AWK} 'BEGIN{FS="|"} /^#/{next} {print $1}' ${TESTLIST} | sed 's; ;;g'`
fi

if test -z "${all_tests}" ; then
    echo "$0:  No tests specified"
    exit 0
fi


# fail/pass/total counts
fail=0
pass=0
skip=0
tot=0

cat << EOF

srcdir                ${srcdir}
top_srcdir            ${top_srcdir}

AWK                   ${AWK}
ERRDIR                ${ERRDIR}
GERBV                 ${GERBV}
GERBV_DEFAULT_FLAGS   ${GERBV_DEFAULT_FLAGS}
INDIR                 ${INDIR}
OUTDIR                ${OUTDIR}
REFDIR                ${REFDIR}
GENINCDIR             ${GENINCDIR}
TESTLIST              ${TESTLIST}

ImageMagick Tools:

IM_ANIMATE               ${IM_ANIMATE}
IM_COMPARE               ${IM_COMPARE}
IM_COMPOSITE             ${IM_COMPOSITE}
IM_CONVERT               ${IM_CONVERT}
IM_DISPLAY               ${IM_DISPLAY}
IM_MONTAGE               ${IM_MONTAGE}

EOF

for t in $all_tests ; do
    show_sep
    echo "Test:  $t"

    tot=`expr $tot + 1`

    ######################################################################
    #
    # extract the details for the test
    #

    # A platform overlay (golden-<os>/) wins over the shared golden/
    # unless an explicit -g was given; see the OS_REFDIR note above.
    if test -f "${OS_REFDIR}/${t}.png" && test "X${golden_explicit}" != "Xyes" ; then
	refpng="${OS_REFDIR}/${t}.png"
    else
	refpng="${REFDIR}/${t}.png"
    fi
    outpng="${OUTDIR}/${t}.png"
    errdir="${ERRDIR}/${t}"

    # test_name | layout file(s) | [optional arguments to gerbv] | [mismatch]
    # "|| true": an unmatched name must reach the skip handling below
    # instead of tripping set -e.
    tmp=`grep "^[ \t]*${t}[ \t]*|" $TESTLIST || true`
    name=`echo $tmp | $AWK 'BEGIN{FS="|"} {print $1}'`
    files=`echo $tmp | $AWK 'BEGIN{FS="|"} {print $2}'`
    # Trim the arguments field: an empty-but-present field (e.g. for
    # "mismatch" entries) must not count as "arguments specified", or it
    # would replace the default export flags.
    args=`echo $tmp | $AWK 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$3); print $3}'`
    mismatch=`echo $tmp | $AWK 'BEGIN{FS="|"} {gsub(/^[ \t]+|[ \t]+$/,"",$4); if($4 == "mismatch"){print "yes"}else{print "no"}}'`

    if test "X${name}" = "X" ; then
	echo "ERROR:  Specified test ${t} does not appear to exist"
	skip=`expr $skip + 1`
	continue
    fi

    ######################################################################
    #
    # check to see if the files we need exist
    #

    missing_files=no
    path_files=""
    for f in $files ; do
	# Files generated by earlier "!" entries live in the build tree and
	# shadow the source inputs/ copy of the same name.
	if test -f ${GENINCDIR}/${f} ; then
	    path_files="${path_files} ${GENINCDIR}/${f}"
	elif test ! -f ${INDIR}/${f} ; then
	    echo "ERROR:  File $f specified as part of the $t test does not exist"
	    missing_files=yes
	else
	    path_files="${path_files} ${INDIR}/${f}"
	fi
    done
    if test "$missing_files" = "yes" ; then
	echo "SKIPPED: ${t} had missing input files"
	skip=`expr $skip + 1`
	continue
    fi
    

    if test "X${args}" != "X" ; then
    	# check if args is starting with '!',
        # then just run gerbv with this args
    	tmp1=`echo ${args} | cut -d! -s -f1`
	tmp1=`echo $tmp1`	# strip whitespaces
    	tmp2=`echo ${args} | cut -d! -s -f2-`
    	if test "X${tmp1}" = "X" -a "X${tmp2}" != "X"; then
	    gerbv_flags="${tmp2}"
	    # Redirect generated "--output=inputs/..." targets into the build
	    # tree and resolve "inputs/..." reads against the source dir.
	    gerbv_flags=`echo "${gerbv_flags}" | sed -e "s|--output=inputs/|--output=${GENINCDIR}/|g" -e "s|inputs/|${INDIR}/|g"`
	    mkdir -p ${GENINCDIR}
	    echo "${GERBV} ${gerbv_flags} ${path_files}"
	    ${GERBV} ${gerbv_flags} ${path_files}
	    echo "EXECUTED ONLY"
	    # Arithmetic expansion, not expr: "expr ... - 1" exits 1 when the
	    # result is 0, which would trip set -e for a leading "!" entry.
	    tot=$((tot - 1))
	    continue
	fi

    	# check if args is starting with '+',
        # then add this args to GERBV_DEFAULT_FLAGS
    	tmp1=`echo ${args} | cut -d+ -s -f1`
	tmp1=`echo $tmp1`	# strip whitespaces
    	tmp2=`echo ${args} | cut -d+ -s -f2-`
    	if test "X${tmp1}" = "X" -a "X${tmp2}" != "X"; then
	    gerbv_flags="${GERBV_DEFAULT_FLAGS} ${tmp2}"
	else
	    gerbv_flags="${args}"
	fi
    else
	gerbv_flags="${GERBV_DEFAULT_FLAGS}"
    fi

    # Resolve "inputs/..." references in per-test arguments against the
    # source inputs/ directory: the suite runs from the build tree, where
    # a bare "inputs/..." would not resolve.
    gerbv_flags=`echo "${gerbv_flags}" | sed "s|inputs/|${INDIR}/|g"`

    ######################################################################
    #
    # export the layout to PNG
    #

    echo "${GERBV} ${gerbv_flags} --output=${outpng} ${path_files}"
    ${GERBV} ${gerbv_flags} --output=${outpng} ${path_files}

    ######################################################################
    #
    # compare to the golden PNG file
    #

    if test "X$regen" != "Xyes" ; then
	if test -f "${refpng}" ; then
	    # Keep the raw MAE reading for the failure message.  The "|| true"
	    # shields set -e from compare's nonzero exit when images differ
	    # (the original pipeline masked it via AWK's exit status).
	    mae=`${IM_COMPARE} -metric MAE $refpng $outpng  null: 2>&1 || true`
	    same=`echo "${mae}" | ${AWK} -v tol="${GERBV_MAE_TOLERANCE:-10}" '{if($1+0 <= tol+0){print "yes"} else {print "no"}}'`
	    # Entries flagged "mismatch" pass when the output *differs* from
	    # the golden reference; invert the comparison result for them.
	    # Only an exact "no" counts as a real difference, so compare
	    # failures can never masquerade as passes.
	    if test "$mismatch" = "yes" ; then
		if test "$same" = "no" ; then same=yes ; else same=no ; fi
	    fi
	    if test "$same" = yes ; then
		echo "PASS"
		pass=`expr $pass + 1`
	    else
		echo "FAILED:  MAE ${mae}  See ${errdir}"
		mkdir -p ${errdir}
		${IM_COMPARE} ${refpng} ${outpng} ${errdir}/compare.png || true
		${IM_COMPOSITE} ${refpng} ${outpng} -compose difference ${errdir}/composite.png || true
		${IM_CONVERT} ${refpng} ${outpng} -compose difference -composite  -colorspace gray   ${errdir}/gray.png || true
cat > ${errdir}/animate.sh << EOF
#!/bin/sh
${IM_CONVERT} -label "%f" ${refpng} ${outpng} miff:- | \
${IM_MONTAGE} - -geometry +0+0 -tile 1x1 miff:- | \
${IM_ANIMATE} -delay 0.5 -loop 0 -
EOF
		chmod a+x ${errdir}/animate.sh
		fail=`expr $fail + 1`
	    fi
	else
	    echo "SKIPPED: No reference file ${refpng}"
	    skip=`expr $skip + 1`
	fi
    else
	echo "Regenerated"
    fi

    
done

show_sep
echo "Passed $pass, failed $fail, skipped $skip out of $tot tests."

rc=0
if test $fail -ne 0 -a "X$regen" != "Xyes" ; then
    rc=1
    echo "To regenerate the correct outputs run: ./run_tests.sh --regen"
fi
if test $skip -ne 0 ; then
    # Skipped tests (missing input or golden files) are reported but do
    # not fail the run.
    echo "Note: $skip test(s) were skipped; skips are not counted as failures."
fi

exit $rc


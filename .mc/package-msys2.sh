#!/bin/bash
#
# Builds a zip containing a QGerbV Windows MSYS2 UCRT64 binary distribution.
#
# windeployqt (from the MSYS2 qt6-base package) deploys the Qt DLLs and
# plugin directories (platforms/, styles/, imageformats/, ...); an ldd
# pass then discovers the remaining runtime DLL dependencies (MinGW
# runtime, cairo, gettext, ...) from the UCRT64 environment and copies
# the ones windeployqt did not already place.  The result is zipped into
# dist/ with its directory structure intact.
#
# @warning Expects working directory to be set to project root
# @warning Must run inside the MSYS2 UCRT64 environment


set -e

RELEASE_OS="Windows MSYS2 UCRT64"


# Validate environment
for tool in cp find git ldd zip windeployqt; do
	if ! command -v "${tool}" > /dev/null 2>&1; then
		(>&2 echo "\`${tool}' missing")
		exit 1
	fi
done


# Gather information about current build
RELEASE_COMMIT=`git rev-parse HEAD`
RELEASE_COMMIT_SHORT="${RELEASE_COMMIT:0:6}"
RELEASE_DATE=`date --rfc-3339=date`

BUILD_DIRECTORY='build'
EXECUTABLE="${BUILD_DIRECTORY}/qt/Debug/QGerbV.exe"

if [ ! -f "${EXECUTABLE}" ]; then
	(>&2 echo "Error: ${EXECUTABLE} not found - build the msys2-ucrt64-gcc preset first")
	exit 1
fi


# Stage the distribution
DIST_DIRECTORY='dist'
mkdir -p "${DIST_DIRECTORY}"
DIST_DIRECTORY_ABS=`cd "${DIST_DIRECTORY}" && pwd`
TEMPORARY_DIRECTORY=`mktemp --directory`
trap 'rm -rf "${TEMPORARY_DIRECTORY}"' EXIT

cp 'COPYING' "${TEMPORARY_DIRECTORY}/"
cp "${EXECUTABLE}" "${TEMPORARY_DIRECTORY}/"
cp "${BUILD_DIRECTORY}"/src/Debug/libgerbv*.dll "${TEMPORARY_DIRECTORY}/"

cd "${TEMPORARY_DIRECTORY}"

# Deploy Qt DLLs and plugins next to the executable.
windeployqt --no-translations QGerbV.exe

# Discover the remaining runtime DLL dependencies.  ldd in MSYS2 outputs
# lines like:
#     libgcc_s_seh-1.dll => /ucrt64/bin/libgcc_s_seh-1.dll (0x7ff...)
#     KERNEL32.dll => /c/Windows/System32/KERNEL32.dll (0x7ff...)
# We keep only DLLs from /ucrt64/ (the MSYS2 UCRT64 runtime libraries)
# and copy the ones not already deployed by windeployqt.  Scanning every
# staged DLL catches transitive dependencies of the Qt DLLs themselves.
ldd QGerbV.exe ./*.dll 2>/dev/null \
	| grep -i '=> /ucrt64/' \
	| awk '{print $3}' \
	| sort -u \
	| while read -r dll_path; do
		dll_name=`basename "${dll_path}"`
		if [ ! -f "${dll_name}" ]; then
			cp "${dll_path}" .
		fi
	done


# Create the archive (directory structure must be preserved for the Qt
# plugin subdirectories).
RELEASE_FILENAME="gerbv_${RELEASE_DATE}_${RELEASE_COMMIT_SHORT}_(${RELEASE_OS}).zip"

zip --recurse-paths --quiet "${DIST_DIRECTORY_ABS}/${RELEASE_FILENAME}" .

echo "Package created: ${DIST_DIRECTORY}/${RELEASE_FILENAME}"
#!/bin/bash
#
# Builds a zip containing a QGerbV macOS application bundle distribution.
#
# Wraps the built QGerbV executable in a minimal .app bundle and runs
# macdeployqt (from Homebrew's `qt` formula), which copies the Qt
# frameworks/plugins into the bundle and rewrites the absolute install
# names to @executable_path-relative ones.  libgerbv is picked up through
# the build-tree rpath CMake embeds in QGerbV and is copied into
# Contents/Frameworks by macdeployqt as well.
#
# The result is ad-hoc re-signed (install-name edits invalidate the brew
# signatures, and arm64 refuses to run unsigned/invalid binaries) and
# zipped into dist/.
#
# @warning Expects working directory to be set to project root
# @warning Requires macOS with Homebrew qt installed (macdeployqt in PATH)


set -e

RELEASE_OS="macOS"


# Validate environment
for tool in cp find git zip otool codesign install_name_tool macdeployqt; do
	if ! command -v "${tool}" > /dev/null 2>&1; then
		(>&2 echo "\`${tool}' missing")
		exit 1
	fi
done


# Gather information about current build
RELEASE_COMMIT=`git rev-parse HEAD`
RELEASE_COMMIT_SHORT="${RELEASE_COMMIT:0:6}"
RELEASE_DATE=`date +%Y-%m-%d`
RELEASE_VERSION=`git describe --tags --always 2>/dev/null | sed 's/^v//'`

BUILD_DIRECTORY='build-macos-clang'
EXECUTABLE="${BUILD_DIRECTORY}/qt/Debug/QGerbV"

if [ ! -f "${EXECUTABLE}" ]; then
	(>&2 echo "Error: ${EXECUTABLE} not found - build the macos-clang preset first")
	exit 1
fi


# Stage the app bundle
DIST_DIRECTORY='dist'
TEMPORARY_DIRECTORY=`mktemp -d`
trap 'rm -rf "${TEMPORARY_DIRECTORY}"' EXIT

APP_BUNDLE="${TEMPORARY_DIRECTORY}/QGerbV.app"
mkdir -p "${APP_BUNDLE}/Contents/MacOS"

cp 'COPYING' "${TEMPORARY_DIRECTORY}/"
cp "${EXECUTABLE}" "${APP_BUNDLE}/Contents/MacOS/"

cat > "${APP_BUNDLE}/Contents/Info.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
	<key>CFBundleExecutable</key><string>QGerbV</string>
	<key>CFBundleIdentifier</key><string>org.gerbv.QGerbV</string>
	<key>CFBundleName</key><string>QGerbV</string>
	<key>CFBundlePackageType</key><string>APPL</string>
	<key>CFBundleShortVersionString</key><string>${RELEASE_VERSION}</string>
	<key>CFBundleVersion</key><string>${RELEASE_VERSION}</string>
	<key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF


# Deploy Qt frameworks/plugins and rewrite install names.  macdeployqt
# resolves @rpath/libgerbv.1.dylib through the build-tree rpath embedded
# in QGerbV and places it into Contents/Frameworks, adding an
# @executable_path/../Frameworks rpath to the executable.  Unresolvable
# optional plugins (QtVirtualKeyboard & co.) may print ERROR lines; the
# tool still exits 0 and the bundle remains functional.
macdeployqt "${APP_BUNDLE}" -no-strip

# Re-sign ad-hoc so the bundle launches on arm64 after the rewrites.
codesign --force --deep --sign - "${APP_BUNDLE}"


# Create the archive.  Symlinks must be preserved: the Qt framework
# bundles rely on their Versions/ symlink structure.
mkdir -p "${DIST_DIRECTORY}"
DIST_DIRECTORY_ABS=`cd "${DIST_DIRECTORY}" && pwd`
RELEASE_FILENAME="gerbv_${RELEASE_DATE}_${RELEASE_COMMIT_SHORT}_(${RELEASE_OS}).zip"

(
	cd "${TEMPORARY_DIRECTORY}"
	zip --recurse-paths --symlinks --quiet "${DIST_DIRECTORY_ABS}/${RELEASE_FILENAME}" COPYING QGerbV.app
)

echo "Package created: ${DIST_DIRECTORY}/${RELEASE_FILENAME}"
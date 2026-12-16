#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
source_app="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
archive="$(cd "$(dirname "$2")" && pwd)/$(basename "$2")"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
# First verify the original and its x86_64/macOS 14 dynamic dependencies.
"$(dirname "$0")/verify-intel-studio.sh" "$source_app"
app="$work/Studio Sampler.app"
ditto "$source_app" "$app"
plist="$app/Contents/Info.plist"
mv "$app/Contents/MacOS/Studio" "$app/Contents/MacOS/StudioSampler"
for spec in \
    'CFBundleIdentifier=org.studioproject.sampler' \
    'CFBundleExecutable=StudioSampler' \
    'CFBundleName=Studio Sampler' \
    'CFBundleDisplayName=Studio Sampler'
do
    key="${spec%%=*}"
    /usr/libexec/PlistBuddy -c "Delete :$key" "$plist" 2>/dev/null || true
    /usr/libexec/PlistBuddy -c "Add :$key string ${spec#*=}" "$plist"
done
for key in CFBundleDocumentTypes UTExportedTypeDeclarations UTImportedTypeDeclarations \
    NSMicrophoneUsageDescription NSLocationUsageDescription NSLocationWhenInUseUsageDescription
do
    /usr/libexec/PlistBuddy -c "Delete :$key" "$plist" 2>/dev/null || true
done
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = org.studioproject.sampler
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = StudioSampler
if /usr/libexec/PlistBuddy -c 'Print :CFBundleDocumentTypes' "$plist" >/dev/null 2>&1; then exit 1; fi
plutil -lint "$plist"
codesign --force --deep --sign - "$app"
codesign --verify --deep --strict "$app"
ditto -c -k --sequesterRsrc --keepParent "$app" "$archive"
ditto -x -k "$archive" "$work/extracted"
verified="$work/extracted/Studio Sampler.app/Contents/MacOS/StudioSampler"
test -x "$verified"
codesign --verify --deep --strict "$work/extracted/Studio Sampler.app"
"$verified" --studio-test-sampler-bundle

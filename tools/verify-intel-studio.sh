#!/bin/bash
set -euo pipefail

app="${1:?Usage: verify-intel-studio.sh /path/to/Studio.app [approved-icon.png]}"
approved_icon="${2:-}"
executable="$app/Contents/MacOS/Studio"
plist="$app/Contents/Info.plist"

test "$(basename "$app")" = Studio.app
test -x "$executable"
plutil -lint "$plist"
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIdentifier' "$plist")" = "${STUDIO_EXPECTED_BUNDLE_ID:-org.studioproject.tracktion}"
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleExecutable' "$plist")" = Studio
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleDocumentTypes:0:LSItemContentTypes:0' "$plist")" = org.studioproject.project
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleDocumentTypes:0:LSTypeIsPackage' "$plist")" = true
test "$(/usr/libexec/PlistBuddy -c 'Print :UTExportedTypeDeclarations:0:UTTypeTagSpecification:public.filename-extension:0' "$plist")" = studio
test "$(/usr/libexec/PlistBuddy -c 'Print :UTExportedTypeDeclarations:0:UTTypeConformsTo:0' "$plist")" = com.apple.package
test "$(/usr/libexec/PlistBuddy -c 'Print :CFBundleDocumentTypes:0:CFBundleTypeIconFile' "$plist")" = StudioDocument.icns
test -s "$app/Contents/Resources/StudioDocument.icns"
test -n "$(/usr/libexec/PlistBuddy -c 'Print :NSMicrophoneUsageDescription' "$plist")"
test -n "$(/usr/libexec/PlistBuddy -c 'Print :NSLocationUsageDescription' "$plist")"
test -n "$(/usr/libexec/PlistBuddy -c 'Print :NSLocationWhenInUseUsageDescription' "$plist")"
test "$(lipo -archs "$executable")" = x86_64
xcrun vtool -show-build "$executable" | grep -Eq '^[[:space:]]+minos 14\.0(\.0)?$'
otool -L "$executable"

# The executable's deployment target alone does not constrain its dylibs.
# Reject a newer Homebrew bottle even when it loads successfully on CI's OS.
find "$app/Contents/Frameworks" -type f -name '*.dylib' -print0 | while IFS= read -r -d '' library; do
    case " $(lipo -archs "$library") " in
        *" x86_64 "*) ;;
        *) echo "Bundled library lacks x86_64: $library" >&2; exit 1 ;;
    esac
    minimum=$(xcrun vtool -show-build "$library" | awk '$1 == "minos" || $1 == "version" { print $2; exit }')
    if [[ -z "$minimum" ]] || ! awk -v v="$minimum" 'BEGIN { split(v,a,"."); exit !(a[1]<14 || (a[1]==14 && a[2]==0)) }'; then
        echo "Bundled library requires macOS $minimum, above Studio's 14.0 baseline: $library" >&2
        exit 1
    fi
    echo "Bundled $(basename "$library"): x86_64, minimum macOS $minimum"
done

if [[ -n "$approved_icon" ]]; then
    dimensions="$(sips -g pixelWidth -g pixelHeight "$approved_icon")"
    grep -Eq '^[[:space:]]+pixelWidth: 1024$' <<< "$dimensions"
    grep -Eq '^[[:space:]]+pixelHeight: 1024$' <<< "$dimensions"
    icon=$(/usr/libexec/PlistBuddy -c 'Print :CFBundleIconFile' "$plist")
    test "$icon" = AppIcon.icns
    test -s "$app/Contents/Resources/$icon"
fi

codesign --verify --deep --strict "$app"

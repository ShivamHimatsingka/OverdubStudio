#!/bin/bash
# Builds, tests, signs, notarises and packages Overdub Studio for macOS.
#   DEVELOPER_ID="Developer ID Application: Name (TEAMID)"   -> signs for distribution (otherwise ad-hoc, for testing only)
#   NOTARY_PROFILE="profile-name"                            -> a notarytool keychain profile (xcrun notarytool store-credentials)
set -euo pipefail
cd "$(dirname "$0")/.."
APP="build/Overdub_artefacts/Release/Overdub Studio.app"
VERSION=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$APP/Contents/Info.plist" 2>/dev/null || echo "0")
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build build
APP="build/Overdub_artefacts/Release/Overdub Studio.app"
VERSION=$(/usr/libexec/PlistBuddy -c "Print CFBundleShortVersionString" "$APP/Contents/Info.plist")

if [ "${SKIP_TESTS:-0}" = "1" ]; then echo "(skipping the self-test: SKIP_TESTS=1, for pipeline checks only)"; else
echo "== self-test"
rm -f "$HOME/Library/Application Support/OverdubStudio/test.txt"
"$APP/Contents/MacOS/Overdub Studio" --test &
TP=$!; while kill -0 $TP 2>/dev/null; do sleep 5; done
head -1 "$HOME/Library/Application Support/OverdubStudio/test.txt"
if ! head -1 "$HOME/Library/Application Support/OverdubStudio/test.txt" | grep -q " 0 failed"; then echo "self-test failed: not releasing"; exit 1; fi
fi

echo "== sign"
ENT=$(mktemp).entitlements
cat > "$ENT" <<PL
<?xml version="1.0" encoding="UTF-8"?><!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd"><plist version="1.0"><dict>
<key>com.apple.security.device.audio-input</key><true/><key>com.apple.security.cs.disable-library-validation</key><true/><key>com.apple.security.cs.allow-unsigned-executable-memory</key><true/><key>com.apple.security.cs.allow-jit</key><true/>
</dict></plist>
PL
if [ -n "${DEVELOPER_ID:-}" ]; then
  codesign --force --deep --options runtime --timestamp --entitlements "$ENT" --sign "$DEVELOPER_ID" "$APP"
else
  echo "(no DEVELOPER_ID: ad-hoc signature, this build will not pass Gatekeeper on other Macs)"
  codesign --force --deep --options runtime --entitlements "$ENT" --sign - "$APP"
fi
codesign --verify --deep --strict --verbose=2 "$APP"

echo "== package"
STAGE=$(mktemp -d); cp -R "$APP" "$STAGE/"; ln -s /Applications "$STAGE/Applications"
DMG="dist/OverdubStudio-$VERSION.dmg"; mkdir -p dist; rm -f "$DMG"
hdiutil create -volname "Overdub Studio $VERSION" -srcfolder "$STAGE" -ov -format UDZO "$DMG" >/dev/null
[ -n "${DEVELOPER_ID:-}" ] && codesign --force --sign "$DEVELOPER_ID" --timestamp "$DMG"

if [ -n "${DEVELOPER_ID:-}" ] && [ -n "${NOTARY_PROFILE:-}" ]; then
  echo "== notarise"
  xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$DMG"
else
  echo "(skipping notarisation: set DEVELOPER_ID and NOTARY_PROFILE)"
fi
shasum -a 256 "$DMG" | tee "$DMG.sha256"
echo "done: $DMG"

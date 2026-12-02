#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
out="$PWD/build/ios"
app="$out/Payload/WireTone.app"
mkdir -p "$app"
sdk="$(xcrun --sdk iphoneos --show-sdk-path)"
xcrun --sdk iphoneos clang++ -isysroot "$sdk" -target arm64-apple-ios15.0 -std=c++17 -O2 -fobjc-arc -fblocks \
  ios/main.mm mobile/receiver.cpp -framework UIKit -framework Foundation -framework AVFoundation -framework AudioToolbox \
  -o "$app/WireTone"
cp ios/Info.plist "$app/Info.plist"
plutil -convert binary1 "$app/Info.plist"
printf 'APPL????' > "$app/PkgInfo"
xcrun lipo "$app/WireTone" -verify_arch arm64
(cd "$out" && /usr/bin/zip -q -r WireTone.ipa Payload)
unzip -t "$out/WireTone.ipa"

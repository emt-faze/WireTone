#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
platform="${1:-iphoneos}"
case "$platform" in
  iphoneos) out="$PWD/build/ios"; arch=arm64; target=arm64-apple-ios15.0 ;;
  iphonesimulator) out="$PWD/build/ios-simulator"; arch="$(uname -m)"; target="$arch-apple-ios15.0-simulator" ;;
  *) exit 2 ;;
esac
app="$out/Payload/WireTone.app"
mkdir -p "$app"
sdk="$(xcrun --sdk "$platform" --show-sdk-path)"
xcrun --sdk "$platform" clang++ -isysroot "$sdk" -target "$target" -std=c++17 -O2 -fobjc-arc -fblocks \
  ios/main.mm mobile/receiver.cpp -framework UIKit -framework Foundation -framework QuartzCore -framework AVFoundation -framework AudioToolbox \
  -o "$app/WireTone"
cp ios/Info.plist "$app/Info.plist"
catalog="$out/Assets.xcassets"
mkdir -p "$catalog"
cp -R ios/Assets.xcassets/. "$catalog/"
icons="$catalog/AppIcon.appiconset"
for pixels in 20 29 40 58 60 76 80 87 120 152 167 180; do
  sips -z "$pixels" "$pixels" assets/receiver.png --out "$icons/icon-$pixels.png" >/dev/null
done
cp assets/receiver.png "$icons/icon-1024.png"
cp "$icons/icon-180.png" "$app/ReceiverMark.png"
xcrun actool "$catalog" --compile "$app" --platform "$platform" --minimum-deployment-target 15.0 \
  --target-device iphone --target-device ipad --app-icon AppIcon --output-partial-info-plist "$out/icons.plist"
python3 - "$app/Info.plist" "$out/icons.plist" "$platform" <<'PY'
import pathlib, plistlib, sys
info, icons = map(pathlib.Path, sys.argv[1:3])
metadata = plistlib.loads(info.read_bytes())
metadata.update(plistlib.loads(icons.read_bytes()))
for key in ("CFBundleIcons", "CFBundleIcons~ipad"):
    assert metadata[key]["CFBundlePrimaryIcon"]["CFBundleIconFiles"]
if sys.argv[3] == "iphonesimulator":
    metadata["CFBundleSupportedPlatforms"] = ["iPhoneSimulator"]
info.write_bytes(plistlib.dumps(metadata, fmt=plistlib.FMT_BINARY))
PY
test -s "$app/Assets.car"
plutil -convert binary1 "$app/Info.plist"
printf 'APPL????' > "$app/PkgInfo"
xcrun lipo "$app/WireTone" -verify_arch "$arch"
if [ "$platform" = iphonesimulator ]; then
  codesign --force --sign - "$app"
  exit 0
fi
(cd "$out" && /usr/bin/zip -q -r WireTone.ipa Payload)
unzip -t "$out/WireTone.ipa"

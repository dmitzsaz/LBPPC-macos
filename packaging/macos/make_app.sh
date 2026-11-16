#!/usr/bin/env bash
# macOS: out/LBPPC.app, which opens the launcher of this checkout (build.sh builds the game into out/).
# The launcher's Python is .venv-mac (Tk and Pillow): brew install python-tk@3.15; python3 -m venv .venv-mac;
# .venv-mac/bin/pip install pillow.
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
root=$PWD
[[ -x .venv-mac/bin/python ]] || { echo 'Need .venv-mac with Tk and Pillow (see the top of this file).' >&2; exit 1; }
app=out/LBPPC.app
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cat > "$app/Contents/MacOS/LBPPC" <<SH
#!/bin/bash
cd "$root" && exec "$root/.venv-mac/bin/python" "$root/launcher/lbppc_launcher.py" "\$@"
SH
chmod +x "$app/Contents/MacOS/LBPPC"
iconset=$(mktemp -d)/LBPPC.iconset
mkdir -p "$iconset"
for size in 16 32 64 128 256 512; do
    sips -z $size $size launcher/assets/logo.png --out "$iconset/icon_${size}x${size}.png" >/dev/null
    sips -z $((size * 2)) $((size * 2)) launcher/assets/logo.png --out "$iconset/icon_${size}x${size}@2x.png" >/dev/null
done
iconutil -c icns "$iconset" -o "$app/Contents/Resources/LBPPC.icns"
cat > "$app/Contents/Info.plist" <<PL
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
  <key>CFBundleName</key><string>LBPPC</string>
  <key>CFBundleIdentifier</key><string>com.lbppc.launcher.local</string>
  <key>CFBundleExecutable</key><string>LBPPC</string>
  <key>CFBundleIconFile</key><string>LBPPC</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>LSMinimumSystemVersion</key><string>14.0</string>
  <key>NSHighResolutionCapable</key><true/>
</dict></plist>
PL
echo "Built $root/$app"

#!/bin/zsh
# Build "Nextion Uploader.app" (default: ~/Applications) from nextion_uploader_app.py
# and nextion_upload.py. Re-run after changing either script.
#   usage: scripts/make_uploader_app.sh [DEST_DIR]
set -e
HERE=${0:A:h}
DEST=${1:-$HOME/Applications}
APP="$DEST/Nextion Uploader.app"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$HERE/nextion_upload.py" "$HERE/nextion_uploader_app.py" "$APP/Contents/Resources/"

cat > "$APP/Contents/Info.plist" <<'EOF'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>Nextion Uploader</string>
  <key>CFBundleDisplayName</key><string>Nextion Uploader</string>
  <key>CFBundleIdentifier</key><string>local.totalcontrol.nextion-uploader</string>
  <key>CFBundleExecutable</key><string>nextion-uploader</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>1.0</string>
  <key>NSHighResolutionCapable</key><true/>
</dict>
</plist>
EOF

cat > "$APP/Contents/MacOS/nextion-uploader" <<'EOF'
#!/bin/sh
# Run the uploader window with a Python that has Tk (python.org builds first).
APP_PY="$(dirname "$0")/../Resources/nextion_uploader_app.py"
for py in /Library/Frameworks/Python.framework/Versions/3.*/bin/python3 /opt/homebrew/bin/python3 /usr/bin/python3; do
  if [ -x "$py" ] && "$py" -I -c "import tkinter; tkinter.Tcl()" 2>/dev/null; then
    exec "$py" -I "$APP_PY"
  fi
done
osascript -e 'display alert "Nextion Uploader" message "No Python with Tkinter found. Install Python from python.org."'
EOF
chmod +x "$APP/Contents/MacOS/nextion-uploader"
echo "Built $APP"

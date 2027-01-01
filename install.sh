#!/bin/bash
# Builds the helper and starts it in the background for the current user.
# Run it again after an update. No sudo needed.
set -eu

LABEL=local.razer-kvm-fix
SRC="$(cd "$(dirname "$0")" && pwd)/razer-kvm-fix.c"
DIR="$HOME/Library/Application Support/razer-kvm-fix"
BIN="$DIR/razer-kvm-fix"
PLIST="$HOME/Library/LaunchAgents/$LABEL.plist"
LOG="$HOME/Library/Logs/razer-kvm-fix.log"

if [ "$(uname)" != Darwin ]; then
    echo "This only works on macOS. Run it on the Mac, not the PC."
    exit 1
fi
if ! xcode-select -p >/dev/null 2>&1; then
    xcode-select --install || true
    echo "Apple's Command Line Tools are needed. Finish that installer, then run this again."
    exit 1
fi

mkdir -p "$DIR" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"

echo "Building..."
clang -O2 -Wall -o "$BIN.new" "$SRC" -framework CoreFoundation -framework IOKit

launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
mv -f "$BIN.new" "$BIN"

echo
echo "Before:"
"$BIN" status || true
echo
echo "After:"
"$BIN" fix || true

cat > "$PLIST" <<PLIST_XML
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key><string>$LABEL</string>
    <key>ProgramArguments</key>
    <array><string>$BIN</string><string>watch</string></array>
    <key>RunAtLoad</key><true/>
    <key>KeepAlive</key><true/>
    <key>StandardOutPath</key><string>$LOG</string>
    <key>StandardErrorPath</key><string>$LOG</string>
</dict>
</plist>
PLIST_XML
plutil -lint -s "$PLIST"

# Right after a bootout, launchd can refuse the first attempt.
echo
for _ in 1 2 3 4 5; do
    if launchctl bootstrap "gui/$(id -u)" "$PLIST" 2>/dev/null; then
        echo "Installed. It runs in the background and starts at login."
        echo "Log: $LOG"
        exit 0
    fi
    sleep 1
done
echo "Built, but the background helper did not start. To see why, run:"
echo "  launchctl bootstrap gui/$(id -u) \"$PLIST\""
exit 1

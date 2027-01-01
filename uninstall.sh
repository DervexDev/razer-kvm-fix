#!/bin/bash
# Stops the helper and removes everything install.sh created.
set -eu

LABEL=local.razer-kvm-fix

if [ "$(uname)" != Darwin ]; then
    echo "This only works on macOS. Run it on the Mac, not the PC."
    exit 1
fi

launchctl bootout "gui/$(id -u)/$LABEL" 2>/dev/null || true
rm -f "$HOME/Library/LaunchAgents/$LABEL.plist"
rm -rf "$HOME/Library/Application Support/razer-kvm-fix"
rm -f "$HOME/Library/Logs/razer-kvm-fix.log"
echo "Removed."

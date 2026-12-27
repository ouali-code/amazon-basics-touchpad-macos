#!/bin/bash
ID=local.amazon-touchpad

launchctl bootout "gui/$(id -u)/$ID" 2>/dev/null
pkill -x trackpad-settings
rm -f "$HOME/Library/LaunchAgents/$ID.plist" "$HOME/Library/Logs/trackpad-amazon.log"
rm -rf "$HOME/Applications/Trackpad Amazon.app" "$HOME/Applications/PadGlisse.app"
defaults delete $ID 2>/dev/null
for permission in Accessibility PostEvent ListenEvent; do
  tccutil reset $permission $ID >/dev/null 2>&1
done
echo "Removed."

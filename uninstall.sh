#!/bin/bash
# Removes both apps and their settings. The OpenCore patch is separate: see opencore/patch.py --remove.
ID=local.amazon-touchpad
launchctl bootout "gui/$(id -u)/$ID" 2>/dev/null
rm -f "$HOME/Library/LaunchAgents/$ID.plist" "$HOME/Library/Logs/trackpad-amazon.log"
pkill -x trackpad-settings
rm -rf "$HOME/Applications/Trackpad Amazon.app" "$HOME/Applications/PadGlisse.app"
defaults delete $ID 2>/dev/null
for s in Accessibility PostEvent ListenEvent; do tccutil reset $s $ID >/dev/null 2>&1; done
echo "Removed."

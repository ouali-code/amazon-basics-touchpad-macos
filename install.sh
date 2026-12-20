#!/bin/bash
# Installs the trackpad program (started at login) and its settings app for the current user. No sudo needed.
set -e
cd "$(dirname "$0")"; sh build.sh
ID=local.amazon-touchpad; APP="$HOME/Applications/Trackpad Amazon.app"; SET="$HOME/Applications/PadGlisse.app"; PL="$HOME/Library/LaunchAgents/$ID.plist"; LOG="$HOME/Library/Logs/trackpad-amazon.log"
launchctl bootout "gui/$(id -u)/$ID" 2>/dev/null && sleep 3 || true
pkill -x trackpad-settings || true
mkdir -p "$APP/Contents/MacOS" "$SET/Contents/MacOS" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
cp build/trackpad "$APP/Contents/MacOS/trackpad"
cp build/settings "$SET/Contents/MacOS/trackpad-settings"
python3 -I - "$APP" "$PL" "$LOG" "$ID" "$SET" <<'PY'
import plistlib, sys
app, pl, log, ident, settings = sys.argv[1:]
for path, exe, bundle, name in (app, "trackpad", ident, "Trackpad Amazon"), (settings, "trackpad-settings", ident + ".settings", "PadGlisse"):
    with open(path + "/Contents/Info.plist", "wb") as f:
        plistlib.dump(dict(CFBundleExecutable=exe, CFBundleIdentifier=bundle, CFBundleName=name, CFBundlePackageType="APPL",
                           CFBundleShortVersionString="1.1", CFBundleVersion="2", LSUIElement=True), f)
with open(pl, "wb") as f:
    plistlib.dump(dict(Label=ident, ProgramArguments=[app + "/Contents/MacOS/trackpad", "--service"], RunAtLoad=True, KeepAlive=True,
                       LimitLoadToSessionType="Aqua", ProcessType="Interactive", ThrottleInterval=5, StandardOutPath=log, StandardErrorPath=log), f)
PY
codesign --force -s - "$APP"; codesign --force -s - "$SET"
# A rebuilt app has a new signature: the old permission no longer counts, so ask again.
for s in Accessibility PostEvent ListenEvent; do tccutil reset $s $ID >/dev/null 2>&1 || true; done
ok=; for i in 1 2 3 4 5; do launchctl bootstrap "gui/$(id -u)" "$PL" 2>/dev/null && { ok=1; break; }; sleep 3; done
[ -n "$ok" ] || { echo "Could not start it now. Log out and back in."; exit 1; }
open "$SET"
open "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"
echo "Installed. Turn on \"Trackpad Amazon\" in Privacy & Security > Accessibility (and Input Monitoring if it is listed). The hand icon in the menu bar opens the settings."

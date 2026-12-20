#!/bin/bash
# Installs the app for the current user and starts it at login. No sudo needed.
# Options are passed on to the program, for example: bash install.sh --pointer 1.5 --scroll 1.2
set -e
cd "$(dirname "$0")"; sh build.sh
ID=local.amazon-touchpad; APP="$HOME/Applications/Trackpad Amazon.app"; PL="$HOME/Library/LaunchAgents/$ID.plist"; LOG="$HOME/Library/Logs/trackpad-amazon.log"
launchctl bootout "gui/$(id -u)/$ID" 2>/dev/null && sleep 3 || true
mkdir -p "$APP/Contents/MacOS" "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
cp build/trackpad "$APP/Contents/MacOS/trackpad"
python3 -I - "$APP" "$PL" "$LOG" "$ID" "$@" <<'PY'
import plistlib, sys
app, pl, log, ident, *opts = sys.argv[1:]
with open(app + "/Contents/Info.plist", "wb") as f:
    plistlib.dump(dict(CFBundleExecutable="trackpad", CFBundleIdentifier=ident, CFBundleName="Trackpad Amazon", CFBundlePackageType="APPL",
                       CFBundleShortVersionString="1.0", CFBundleVersion="1", LSUIElement=True), f)
with open(pl, "wb") as f:
    plistlib.dump(dict(Label=ident, ProgramArguments=[app + "/Contents/MacOS/trackpad", "--service", *opts], RunAtLoad=True, KeepAlive=True,
                       LimitLoadToSessionType="Aqua", ProcessType="Interactive", ThrottleInterval=5, StandardOutPath=log, StandardErrorPath=log), f)
PY
codesign --force -s - "$APP"
# A rebuilt app has a new signature: the old permission no longer counts, so ask again.
for s in Accessibility PostEvent ListenEvent; do tccutil reset $s $ID >/dev/null 2>&1 || true; done
ok=; for i in 1 2 3 4 5; do launchctl bootstrap "gui/$(id -u)" "$PL" 2>/dev/null && { ok=1; break; }; sleep 3; done
[ -n "$ok" ] || { echo "Could not start it now. Log out and back in."; exit 1; }
open "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"
echo "Installed. Turn on \"Trackpad Amazon\" in Privacy & Security > Accessibility (and Input Monitoring if it is listed)."

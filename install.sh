#!/bin/bash
set -e
cd "$(dirname "$0")"
./build.sh

ID=local.amazon-touchpad
DRIVER="$HOME/Applications/Trackpad Amazon.app"
PANEL="$HOME/Applications/PadGlisse.app"
AGENT="$HOME/Library/LaunchAgents/$ID.plist"
LOG="$HOME/Library/Logs/trackpad-amazon.log"
VERSION=2.0

make_app() {
  local app=$1 program=$2 executable=$3 identifier=$4 name=$5
  mkdir -p "$app/Contents/MacOS"
  cp "$program" "$app/Contents/MacOS/$executable"
  local info="$app/Contents/Info.plist"
  plutil -create xml1 "$info"
  plutil -insert CFBundleExecutable -string "$executable" "$info"
  plutil -insert CFBundleIdentifier -string "$identifier" "$info"
  plutil -insert CFBundleName -string "$name" "$info"
  plutil -insert CFBundlePackageType -string APPL "$info"
  plutil -insert CFBundleShortVersionString -string "$VERSION" "$info"
  plutil -insert CFBundleVersion -string "$VERSION" "$info"
  plutil -insert LSUIElement -bool true "$info"
  codesign --force -s - "$app"
}

make_agent() {
  plutil -create xml1 "$AGENT"
  plutil -insert Label -string "$ID" "$AGENT"
  plutil -insert ProgramArguments -json '[]' "$AGENT"
  plutil -insert ProgramArguments.0 -string "$DRIVER/Contents/MacOS/trackpad" "$AGENT"
  plutil -insert ProgramArguments.1 -string --service "$AGENT"
  plutil -insert RunAtLoad -bool true "$AGENT"
  plutil -insert KeepAlive -bool true "$AGENT"
  plutil -insert LimitLoadToSessionType -string Aqua "$AGENT"
  plutil -insert ProcessType -string Interactive "$AGENT"
  plutil -insert ThrottleInterval -integer 5 "$AGENT"
  plutil -insert StandardOutPath -string "$LOG" "$AGENT"
  plutil -insert StandardErrorPath -string "$LOG" "$AGENT"
}

start_agent() {
  for attempt in 1 2 3 4 5; do
    launchctl bootstrap "gui/$(id -u)" "$AGENT" 2>/dev/null && return
    sleep 3
  done
  echo "Could not start it now. Log out and back in."
  exit 1
}

if launchctl bootout "gui/$(id -u)/$ID" 2>/dev/null; then sleep 3; fi
pkill -x trackpad-settings || true
mkdir -p "$HOME/Library/LaunchAgents" "$HOME/Library/Logs"
make_app "$DRIVER" build/trackpad trackpad "$ID" "Trackpad Amazon"
make_app "$PANEL" build/settings trackpad-settings "$ID.settings" PadGlisse
make_agent

for permission in Accessibility PostEvent ListenEvent; do
  tccutil reset $permission $ID >/dev/null 2>&1 || true
done
start_agent
open "$PANEL"
open "x-apple.systempreferences:com.apple.preference.security?Privacy_Accessibility"
echo 'Installed. Turn on "Trackpad Amazon" in Privacy & Security > Accessibility'
echo '(and Input Monitoring if it is listed).'
echo "The hand icon in the menu bar opens the settings."

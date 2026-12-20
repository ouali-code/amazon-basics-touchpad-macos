# PadGlisse: Amazon Basics touchpad on macOS

**Sold as “not compatible with macOS”. Now it works.**

Makes the **Amazon Basics wired USB-C touchpad** (USB ID `248a:8278`) work like a real trackpad on a hackintosh: two-finger scrolling with inertia, zoom, desktop switching, Mission Control and more. Without this, macOS only treats it as a basic mouse. **PadGlisse**, the menu bar app, changes the speed and the gestures.

*[Résumé en français](#en-français) plus bas.*

<img src="padglisse.png" width="322" alt="PadGlisse settings panel: speed sliders, one checkbox per gesture, and menus for the edges and corners">

## Before you start

- **Only this touchpad is supported.** Check that System Information > USB shows vendor `0x248a`, product `0x8278`.
- **You need an Intel hackintosh that boots with OpenCore.** The fix includes a kernel patch. Real Macs and Apple silicon are not supported.
- **Tested on one machine only:** macOS 15.8.3 (Darwin 24.6). The patch is limited to macOS 15, and any macOS update may break it.
- **Back up your EFI partition**, and keep a USB stick that can boot your machine.

## Install

You need Apple's command line tools (`xcode-select --install`).

**1. Patch OpenCore.** Find your EFI partition with `diskutil list`, then mount it and give the script the path of its `OC` folder. Replace `disk0s1` with yours:

```bash
sudo diskutil mount disk0s1
sudo python3 opencore/patch.py /Volumes/EFI/EFI/OC
```

The script saves a dated copy of `config.plist` and stops if anything other than its own entries would change. Restart.

**2. Install the app:**

```bash
bash install.sh
```

Turn on **Trackpad Amazon** in System Settings > Privacy & Security > Accessibility. It starts by itself at every login.

**3. Change the settings.** Click the hand icon in the menu bar to set the speed, turn gestures on or off, choose what the edges and corners do, or pause the trackpad (it then works as a plain mouse). Changes apply at once. The icon comes from **PadGlisse** in `~/Applications`; tick "Open at login" to keep it after a restart.

## Gestures

| Fingers | Gesture | Action |
|---|---|---|
| 1 | tap | click |
| 1 | slide on the right edge | volume |
| 1 | slide on the left edge | brightness of the screen under the pointer |
| 1 | tap the top left corner | open an app (Launchpad unless you choose another) |
| 1 | tap the top right corner | mute |
| 2 | slide | scroll, with inertia; left or right for previous or next page |
| 2 | tap | right click |
| 2 | double tap | smart zoom |
| 2 | pinch or spread | zoom |
| 2 | slide in from the right edge | Notification Center |
| 2 | slide in from the left edge | Spotlight (or Control Center, or an app) |
| 3 | left or right | change desktop |
| 3 | up | Mission Control |
| 3 | down | windows of the current app (see below) |
| 3 | any direction, if turned on in PadGlisse | drag windows and text (replaces the three gestures above) |
| 3 | tap | middle click |
| 4 | left or right | change tab |
| 4 | up | Mission Control |
| 4 | down | minimize the window |
| 4 | pinch or spread | Launchpad or desktop |
| 4 | tap | screenshot tool |

If three fingers down does nothing, the gesture is off in the Dock:

```bash
defaults write com.apple.dock showAppExposeGestureEnabled -bool true && killall Dock
```

Brightness uses DDC/CI, so the monitor has to support it. It was tested on two external monitors.

## How it works

The touchpad starts as a mouse and switches to Windows Precision Touchpad mode on request. macOS sends it a HID `SET_PROTOCOL` request at startup, and that locks it in mouse mode. Linux does not send this request.

1. `opencore/patch.py` adds an OpenCore patch so that `IOUSBHostHIDDevice::setProtocol` returns without sending anything. **This applies to every USB input device**, not only the touchpad. A small kext without code attaches the standard driver to the touchpad.
2. `trackpad.c` switches the touchpad to touchpad mode, reads up to five fingers, and posts the same kind of events that an Apple trackpad produces.

3. `Settings.swift` is the menu bar app. It writes the preferences and tells the running program to read them again.

## Problems

- **Nothing happens:** look at `~/Library/Logs/trackpad-amazon.log`. `accessibility=0` means that the permission is missing. `still in mouse mode` means that the patch is not active.
- **A gesture is not recognized:** each gesture with three or four fingers writes a line to the log with what the touchpad measured. Include it if you open an issue.
- **It stopped after a macOS update:** the patch probably no longer matches the kernel.

## Uninstall

```bash
bash uninstall.sh
sudo python3 opencore/patch.py /Volumes/EFI/EFI/OC --remove
```

Mount the EFI partition first, as in step 1, and restart afterwards.

## En français

Ce projet fait marcher le **touchpad filaire Amazon Basics USB-C** (`248a:8278`) comme un vrai trackpad sur un hackintosh : défilement, zoom, changement de bureau, Mission Control, volume et luminosité sur les bords.

Il faut un hackintosh Intel avec OpenCore et macOS 15. C'est testé sur une seule machine (macOS 15.8.3). **Sauvegardez votre partition EFI avant de commencer.**

1. Montez la partition EFI, lancez `sudo python3 opencore/patch.py /Volumes/EFI/EFI/OC`, puis redémarrez.
2. Lancez `bash install.sh`, puis activez **Trackpad Amazon** dans Réglages > Confidentialité et sécurité > Accessibilité.
3. Cliquez sur l'icône de main dans la barre des menus pour régler la vitesse, les gestes, les bords et les coins, ou mettre en pause.

## License

[MIT](LICENSE). No warranty: you change your boot configuration at your own risk. This project is not affiliated with Amazon or Apple.

Written with the help of [Claude Code](https://claude.com/claude-code).

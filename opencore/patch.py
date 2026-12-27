#!/usr/bin/env python3
"""Adds (or removes) the OpenCore patch and codeless kext for the Amazon Basics touchpad.

    sudo python3 patch.py /Volumes/EFI/EFI/OC            add
    sudo python3 patch.py /Volumes/EFI/EFI/OC --remove   remove

The patch makes IOUSBHostHIDDevice::setProtocol return success without sending SET_PROTOCOL.
That request locks this touchpad in mouse mode. Linux does not send it.
Everything else in config.plist is checked to be unchanged, and a dated backup is kept next to it.
"""
import os
import plistlib
import shutil
import sys
import time
from pathlib import Path

NAME = "No HID SET_PROTOCOL (Amazon touchpad)"
KEXT = "AmazonTouchpad.kext"
SET_PROTOCOL_START = bytes.fromhex(
    "554889e5415741564154534883ec1049"
    "89fe488bbff00000004885ff743f488d"
    "45d866c700210b"
)
RETURN_SUCCESS = bytes.fromhex("31c0c3")  # xor eax,eax ; ret
MACOS_15 = {"MinKernel": "24.0.0", "MaxKernel": "24.99.99"}

PATCH = {
    "Arch": "x86_64",
    "Base": "",
    "Comment": NAME,
    "Count": 1,
    "Enabled": True,
    "Find": SET_PROTOCOL_START,
    "Identifier": "com.apple.driver.usb.IOUSBHostHIDDevice",
    "Limit": 0,
    "Mask": b"",
    "Replace": RETURN_SUCCESS + SET_PROTOCOL_START[len(RETURN_SUCCESS):],
    "ReplaceMask": b"",
    "Skip": 0,
    **MACOS_15,
}
KEXT_ENTRY = {
    "Arch": "x86_64",
    "BundlePath": KEXT,
    "Comment": "Amazon touchpad uses the kernel HID driver",
    "Enabled": True,
    "ExecutablePath": "",
    "PlistPath": "Contents/Info.plist",
    **MACOS_15,
}


def without_ours(raw):
    config = plistlib.loads(raw)
    kernel = config["Kernel"]
    kernel["Patch"] = [p for p in kernel["Patch"] if p.get("Comment") != NAME]
    kernel["Add"] = [k for k in kernel["Add"] if k.get("BundlePath") != KEXT]
    return config


def copy_kext(oc):
    source = Path(__file__).resolve().parent / KEXT / "Contents/Info.plist"
    target = oc / "Kexts" / KEXT / "Contents"
    target.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target / "Info.plist")


def delete_kext(oc):
    folder = oc / "Kexts" / KEXT
    shutil.rmtree(folder, ignore_errors=True)
    if folder.exists():
        print("This folder could not be deleted, delete it by hand:", folder)


def back_up(path, raw):
    backup = path.with_name(path.name + time.strftime(".before-touchpad-%Y%m%d-%H%M%S"))
    shutil.copyfile(path, backup)
    if backup.read_bytes() != raw:
        sys.exit("The backup is not identical. Nothing was written.")
    return backup


def write_or_restore(path, data, backup):
    try:
        with open(path, "wb") as f:
            f.write(data)
            f.flush()
            os.fsync(f.fileno())
        if path.read_bytes() != data:
            raise OSError("config.plist was not written correctly")
    except BaseException:
        shutil.copyfile(backup, path)
        print("Failed: the previous configuration was put back.")
        raise


def main():
    remove = "--remove" in sys.argv
    folders = [a for a in sys.argv[1:] if a != "--remove"]
    if len(folders) != 1:
        sys.exit(__doc__)
    oc = Path(folders[0])
    path = oc / "config.plist"
    if not path.is_file():
        sys.exit(f"No config.plist in {oc}. Mount your EFI partition and give its OC folder.")

    raw = path.read_bytes()
    config = without_ours(raw)
    if not remove:
        config["Kernel"]["Patch"].append(PATCH)
        config["Kernel"]["Add"].append(KEXT_ENTRY)
    new = plistlib.dumps(config, sort_keys=False)
    if without_ours(new) != without_ours(raw):
        sys.exit("Something else would change. Nothing was written.")

    backup = back_up(path, raw)
    if not remove:
        copy_kext(oc)
    write_or_restore(path, new, backup)
    if remove:
        delete_kext(oc)
    print("Backup:", backup.name)
    print("Removed." if remove else "Added.", "Restart to apply.")


if __name__ == "__main__":
    main()

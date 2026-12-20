#!/usr/bin/env python3
"""Adds (or removes) the OpenCore patch and codeless kext for the Amazon Basics touchpad.

    sudo python3 patch.py /Volumes/EFI/EFI/OC            add
    sudo python3 patch.py /Volumes/EFI/EFI/OC --remove   remove

The patch makes IOUSBHostHIDDevice::setProtocol return success without sending SET_PROTOCOL.
That request locks this touchpad in mouse mode. Linux does not send it.
Everything else in config.plist is checked to be unchanged, and a dated backup is kept next to it.
"""
import os, plistlib, shutil, sys, time

NAME = "No HID SET_PROTOCOL (Amazon touchpad)"
KEXT = "AmazonTouchpad.kext"
FIND = bytes.fromhex("554889e5415741564154534883ec104989fe488bbff00000004885ff743f488d45d866c700210b")
REPLACE = bytes.fromhex("31c0c3") + FIND[3:]          # xor eax,eax ; ret
KERNELS = dict(MinKernel="24.0.0", MaxKernel="24.99.99")  # macOS 15 only

args = [a for a in sys.argv[1:] if a != "--remove"]
remove = "--remove" in sys.argv
if len(args) != 1:
    sys.exit(__doc__)
oc = args[0]
path = os.path.join(oc, "config.plist")
if not os.path.isfile(path):
    sys.exit(f"No config.plist in {oc}. Mount your EFI partition and give the path of its OC folder.")

raw = open(path, "rb").read()
conf, before = plistlib.loads(raw), plistlib.loads(raw)
kernel = conf["Kernel"]
kernel["Patch"] = [p for p in kernel["Patch"] if p.get("Comment") != NAME]
kernel["Add"] = [k for k in kernel["Add"] if k.get("BundlePath") != KEXT]
if not remove:
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), KEXT, "Contents", "Info.plist")
    dst = os.path.join(oc, "Kexts", KEXT, "Contents")
    os.makedirs(dst, exist_ok=True)
    shutil.copyfile(src, os.path.join(dst, "Info.plist"))
    kernel["Patch"].append(dict(Arch="x86_64", Base="", Comment=NAME, Count=1, Enabled=True, Find=FIND,
                                Identifier="com.apple.driver.usb.IOUSBHostHIDDevice", Limit=0, Mask=b"",
                                Replace=REPLACE, ReplaceMask=b"", Skip=0, **KERNELS))
    kernel["Add"].append(dict(Arch="x86_64", BundlePath=KEXT, Comment="Amazon touchpad uses the kernel HID driver",
                              Enabled=True, ExecutablePath="", PlistPath="Contents/Info.plist", **KERNELS))


def others(c):
    """The configuration without our own entries."""
    c = plistlib.loads(plistlib.dumps(c))
    c["Kernel"]["Patch"] = [p for p in c["Kernel"]["Patch"] if p.get("Comment") != NAME]
    c["Kernel"]["Add"] = [k for k in c["Kernel"]["Add"] if k.get("BundlePath") != KEXT]
    return c


out = plistlib.dumps(conf, sort_keys=False)
if others(plistlib.loads(out)) != others(before):
    sys.exit("Something else would change. Nothing was written.")
backup = path + time.strftime(".before-touchpad-%Y%m%d-%H%M%S")
shutil.copyfile(path, backup)
if open(backup, "rb").read() != raw:
    sys.exit("The backup is not identical. Nothing was written.")
try:
    with open(path, "wb") as f:
        f.write(out)
        f.flush()
        os.fsync(f.fileno())
    if open(path, "rb").read() != out:
        raise OSError("config.plist was not written correctly")
except BaseException:
    shutil.copyfile(backup, path)
    print("Failed: the previous configuration was put back.")
    raise
print("Backup:", os.path.basename(backup))
print("Removed." if remove else "Added.", "Restart to apply.")

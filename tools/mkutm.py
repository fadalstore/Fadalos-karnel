#!/usr/bin/env python3
"""Create FadalOS.utm (UTM 4.x QEMU package) around a disk image. Usage: mkutm.py disk.img outdir"""
import sys, os, shutil, uuid, random, plistlib
img, outdir = sys.argv[1], sys.argv[2]
pkg = os.path.join(outdir, "FadalOS.utm"); data = os.path.join(pkg, "Data")
shutil.rmtree(pkg, ignore_errors=True); os.makedirs(data)
shutil.copy(img, os.path.join(data, "fadalos.img"))
with open(os.path.join(data, "fadaldata.img"), "wb") as f: f.truncate(64 * 1024 * 1024)      # blank persistent data disk (virtio-blk)
mac = "52:54:00:%02X:%02X:%02X" % tuple(random.randrange(256) for _ in range(3))
cfg = {
  "Backend": "QEMU", "ConfigurationVersion": 4,
  "Display": [{"Hardware": "VGA", "DynamicResolution": False, "NativeResolution": False,
               "UpscalingFilter": "Nearest", "DownscalingFilter": "Linear"}],
  "Drive": [{"Identifier": str(uuid.uuid4()).upper(), "ImageName": "fadalos.img", "ImageType": "Disk",
             "Interface": "IDE", "InterfaceVersion": 1, "ReadOnly": False},
            {"Identifier": str(uuid.uuid4()).upper(), "ImageName": "fadaldata.img", "ImageType": "Disk",
             "Interface": "VirtIO", "InterfaceVersion": 1, "ReadOnly": False}],
  "Information": {"Name": "FadalOS", "UUID": str(uuid.uuid4()).upper(), "Icon": "linux", "IconCustom": False,
                  "Notes": "FadalOS - UEFI, e1000 network, PS/2 input, virtio data disk + RNG. Type help."},
  "Input": {"MaximumUsbShare": 3, "UsbBusSupport": "3.0", "UsbSharing": False},
  "Network": [{"Hardware": "e1000", "IsolateFromHost": False, "MacAddress": mac, "Mode": "Emulated", "PortForward": []}],
  "QEMU": {"AdditionalArguments": [], "BalloonDevice": False, "DebugLog": False, "Hypervisor": False,
           "PS2Controller": True, "RNGDevice": True, "RTCLocalTime": False, "TPMDevice": False, "TSO": False, "UEFIBoot": True},
  "Serial": [], "Sound": [],
  "Sharing": {"ClipboardSharing": False, "DirectoryShareMode": "None", "DirectoryShareReadOnly": False},
  "System": {"Architecture": "x86_64", "CPU": "default", "CPUCount": 0, "CPUFlagsAdd": [], "CPUFlagsRemove": [],
             "ForceMulticore": False, "JITCacheSize": 0, "MemorySize": 1024, "Target": "q35"},
}
with open(os.path.join(pkg, "config.plist"), "wb") as f: plistlib.dump(cfg, f)
print("UTM package:", pkg)

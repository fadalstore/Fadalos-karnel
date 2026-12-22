#!/usr/bin/env python3
"""Build-independent smoke test for an OVMF/QEMU boot of FadalOS."""

import shutil
import subprocess
import sys
import tempfile
from pathlib import Path


ROOT = Path(__file__).resolve().parent.parent
QEMU = shutil.which("qemu-system-x86_64")
if not QEMU:
    print("qemu_boot_check: qemu-system-x86_64 not found", file=sys.stderr)
    raise SystemExit(1)

firmware = [
    Path("/usr/share/OVMF/OVMF_CODE_4M.fd"),
    Path("/usr/share/OVMF/OVMF_CODE.fd"),
    Path("/usr/share/OVMF/OVMF.fd"),
]
variables = [
    Path("/usr/share/OVMF/OVMF_VARS_4M.fd"),
    Path("/usr/share/OVMF/OVMF_VARS.fd"),
]
code = next((path for path in firmware if path.exists()), None)
vars_template = next((path for path in variables if path.exists()), None)
if code is None or vars_template is None:
    print("qemu_boot_check: OVMF code/variables firmware not found", file=sys.stderr)
    raise SystemExit(1)

boot_disk = ROOT / "build/fadalos.img"
data_disk = ROOT / "build/FadalOS.utm/Data/fadaldata.img"
if not boot_disk.exists():
    print("qemu_boot_check: build/fadalos.img not found; run make image first", file=sys.stderr)
    raise SystemExit(1)
if not data_disk.exists():
    print("qemu_boot_check: persistent data image not found; run make image first", file=sys.stderr)
    raise SystemExit(1)

required = (
    "FadalOS loader",
    "FadalOS 0.1 booting",
    "cpu: gdt + idt ok",
    "net: nic e1000 ready",
    "rng: virtio-rng ready",
    "disk:",
)

with tempfile.TemporaryDirectory(prefix="fadalos-qemu-") as temp:
    temp_dir = Path(temp)
    vars_image = temp_dir / "OVMF_VARS.fd"
    shutil.copyfile(vars_template, vars_image)
    command = [
        QEMU,
        "-machine", "q35",
        "-m", "1024",
        "-smp", "2",
        "-drive", f"if=pflash,format=raw,readonly=on,file={code}",
        "-drive", f"if=pflash,format=raw,file={vars_image}",
        "-drive", f"file={boot_disk},format=raw,if=ide",
        "-drive", f"file={data_disk},format=raw,if=virtio",
        "-netdev", "user,id=n0",
        "-device", "e1000,netdev=n0",
        "-device", "virtio-rng-pci",
        "-serial", "stdio",
        "-monitor", "none",
        "-display", "none",
        "-no-reboot",
    ]
    process = subprocess.Popen(command, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
    try:
        stdout, stderr = process.communicate(timeout=45)
        output = stdout.decode(errors="replace")
    except subprocess.TimeoutExpired as timeout:
        output = timeout.output.decode(errors="replace") if timeout.output else ""
        process.terminate()
        remaining_stdout, remaining_stderr = process.communicate(timeout=5)
        output += remaining_stdout.decode(errors="replace")
        stderr = remaining_stderr

missing = [marker for marker in required if marker not in output]
if missing:
    print("qemu_boot_check: boot smoke test failed; missing:", ", ".join(missing), file=sys.stderr)
    print(f"qemu process return code: {process.returncode}", file=sys.stderr)
    process_error = stderr.decode(errors="replace").strip()
    if process_error:
        print("qemu stderr:", file=sys.stderr)
        print(process_error, file=sys.stderr)
    if output:
        print("serial output:", file=sys.stderr)
        print(output, file=sys.stderr)
    else:
        print("serial output: (empty)", file=sys.stderr)
    raise SystemExit(1)

print("qemu boot smoke test: passed")

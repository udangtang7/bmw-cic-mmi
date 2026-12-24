#!/usr/bin/env python3
"""Build and run synthetic TX10UB fixtures. No device I/O without --device."""
import argparse
from pathlib import Path
import shlex
import shutil
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
DRIVER = Path("cpl/src/tx10ub")
ABI = "tools/radio-sh4-abi"
CFLAGS = ["-std=gnu99", "-DCIC_TX10UB_LAB", "-Wall", "-Wextra", "-Werror",
          "-Icpl/src", "-I"+str(DRIVER)]


def libusb_flags():
    if shutil.which("pkg-config"):
        flags = subprocess.run(["pkg-config", "--cflags", "--libs", "libusb-1.0"],
                               text=True, capture_output=True, timeout=15)
        if flags.returncode == 0:
            return shlex.split(flags.stdout)
    for prefix in ("/opt/homebrew/opt/libusb", "/usr/local/opt/libusb", "/usr"):
        if (Path(prefix)/"include/libusb-1.0/libusb.h").exists():
            return [f"-I{prefix}/include/libusb-1.0", f"-L{prefix}/lib", "-lusb-1.0"]
    return None


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cc", default="cc")
    p.add_argument("--sanitize", action="store_true")
    p.add_argument("--qemu", help="Use a Linux SH4 cross compiler and this user-mode emulator")
    p.add_argument("--device", action="store_true", help="Also read one attached TX10UB's USB descriptors")
    a = p.parse_args()
    if a.qemu and (a.device or a.sanitize):
        p.error("Use native builds for --device and --sanitize")
    libs = None if a.qemu else libusb_flags()
    if a.device and not libs:
        p.error("The optional descriptor probe needs libusb-1.0 and its headers")
    with TemporaryDirectory(prefix="tx10ub-") as td:
        tmp = Path(td)
        def build(*args):
            subprocess.run([a.cc, *CFLAGS, *args], check=True, cwd=ROOT, timeout=120)
        def check(target, *extra):
            subprocess.run([*([a.qemu] if a.qemu else []), target, *extra],
                           check=True, timeout=40, cwd=tmp)
        sources = {name: DRIVER/f"tx_{name}.c" for name in ("bt", "board", "phy", "packet", "usb", "qnx")}
        # Check for accidental activation even if a downstream build globs all C files.
        nm_cmd = subprocess.check_output([a.cc, "-print-prog-name=nm"],
                                         text=True, timeout=15).strip()
        for name, source in sources.items():
            plain = tmp/(name+"-off.o")
            build("-UCIC_TX10UB_LAB", "-c", source, "-o", plain)
            nm = subprocess.check_output([nm_cmd, "-g", plain], text=True, timeout=15)
            if "tx_" in nm or "tx10ub_" in nm:
                raise SystemExit(f"unexpected symbols with lab disabled: {name}")
        print("PASS inactive build, no TX10UB exports", flush=True)
        if a.qemu:
            inc = subprocess.check_output([a.cc, "-print-file-name=include"],
                                          text=True, timeout=15).strip()
            for name, source in sources.items():
                build("-m4", "-ml", "-Wa,--isa=sh4", "-Os", "-fPIC", "-ffreestanding",
                      "-fno-builtin", "-D__QNX__", "-nostdinc", "-isystem", inc,
                      "-I"+ABI, "-c", source, "-o", tmp/(name+".o"))
            print("PASS SH4 freestanding objects using the existing USB declarations", flush=True)
        flags = ["-m4", "-ml", "-static", "-Os"] if a.qemu else ["-O2"]
        if a.sanitize:
            flags += ["-g", "-fsanitize=address,undefined", "-fno-sanitize-recover=all",
                      "-fno-omit-frame-pointer"]
        for name, source in sources.items():
            exe = tmp/name
            units = list(sources.values()) if name == "qnx" else [source]
            build(*flags, "-idirafter", ABI, *units, f"cpl/tests/test_tx_{name}.c", "-o", exe)
            check(exe)
        fake = tmp/"fake-probe"
        build(*flags, "-Icpl/tests/tx_probe", "cpl/tests/tx_probe/test_probe.c",
              sources["usb"], "-o", fake)
        result = subprocess.run([*([a.qemu] if a.qemu else []), fake], cwd=tmp,
                                capture_output=True, text=True, timeout=40)
        if result.returncode:
            raise SystemExit(result.stdout + result.stderr)
        print(result.stdout.splitlines()[-1], flush=True)
        if libs:
            exe = tmp/"probe"
            build(*flags, "tools/tx10ub/probe.c", sources["usb"], *libs, "-o", exe)
            check(exe, "--fixture")
            if a.device:
                result = subprocess.run([exe, "--device"], timeout=15, cwd=tmp)
                raise SystemExit(result.returncode)
        else:
            print("SKIP optional native libusb descriptor probe")
        print("Offline TX10UB checks complete. No physical radio, AP or projection validated.")


if __name__ == "__main__":
    main()

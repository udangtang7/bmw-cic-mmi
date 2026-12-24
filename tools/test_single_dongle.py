#!/usr/bin/env python3
"""Offline manual handoff tests. No QNX runtime, phone, RF, USB or vehicle."""
from pathlib import Path
import shutil
import subprocess
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[1]
TESTS = Path("tools/single_dongle")


def run(*cmd):
    subprocess.run(cmd, cwd=ROOT, check=True, timeout=45)


def main():
    with TemporaryDirectory(prefix="cic-handoff-") as tmp:
        d = Path(tmp)
        cc = ["cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-Ishared",
              f'-DCIC_SWITCH_PATH="{d / "gate"}"']
        run(*cc, "-c", "shared/cic_switch.c", "-o", d / "gate.o")
        run(*cc, "-pthread", TESTS / "test_gate.c", d / "gate.o", "-o", d / "gate-test")
        run(d / "gate-test")
        run("c++", "-std=gnu++98", "-Os", "-fno-rtti", "-fno-exceptions", "-pthread",
            "-DCIC_SINGLE_DONGLE", "-I.", "-Icpl/src/cic", "-Icpl/src/plugin",
            TESTS / "test_cpl_switch.cpp", d / "gate.o", "-o", d / "cp-test")
        run(d / "cp-test")
        print("PASS CarPlay HMI with fake receiver, teardown and AA reacquisition", flush=True)
        run(sys.executable, TESTS / "test_build38.py")
        run(sys.executable, TESTS / "test_aa_switch.py")
        run(sys.executable, TESTS / "test_wireless.py")
        strip = "-Wl,-dead_strip" if sys.platform == "darwin" else "-Wl,--gc-sections"
        run("cc", "-std=gnu99", "-DCICAA_SDK_FREE", "-DCICAA_HOST_TEST",
            "-DCIC_SINGLE_DONGLE", "-DCICAA_EXPERIMENTAL_RADIO", "-pthread",
            "-Iaa/src/libcicaa", "-Iaa/src/common", "-Ishared",
            "-ffunction-sections", "-fdata-sections", strip,
            TESTS / "test_backend.c", "-o", d / "backend-test")
        run(d / "backend-test")
        if not shutil.which("clang++") or not shutil.which("clang"):
            print("SKIP 32-bit syntax checks (Clang missing)")
            return
        # The plugins use a hand-declared 32-bit ABI. Syntax only, not SH4 code.
        syntax = ["-target", "i386-unknown-none", "-ffreestanding", "-fno-builtin",
                  "-fsyntax-only", "-D__QNX__"]
        run("clang", *syntax, "-std=gnu99", "-nostdinc", "-Itools/radio-sh4-abi",
            "shared/cic_switch.c")
        inc = subprocess.check_output(["clang", "-print-resource-dir"], text=True).strip()
        cxx = ["clang++", *syntax, "-std=gnu++98", "-fno-rtti", "-fno-exceptions"]
        run(*cxx, "-Iaa/src/common", "aa/src/plugin/AAPlugin.cpp")
        for options in ([], ["-DCIC_SINGLE_DONGLE"]):
            run("clang", *syntax, *options, "-std=gnu99", "-nostdinc", "-isystem",
                Path(inc) / "include", "-Itools/radio-sh4-abi", "-Iaa/src/libcicaa",
                "-Iaa/src/common", "-Ishared", "-DCICAA_SDK_FREE", "-DCICAA_EXPERIMENTAL_RADIO",
                "aa/src/libcicaa/cicaa.c", "aa/src/libcicaa/aa_pair_ui.c",
                "aa/src/libcicaa/aa_usb_qnx.c", "aa/src/libcicaa/aa_wl_bootstrap.c")
            trigger = ["-DCIC_AA_HEADSET_TRIGGER"] if options else []
            run("clang", *syntax, *trigger, "-std=gnu99", "-nostdinc", "-isystem",
                Path(inc) / "include", "-Itools/radio-sh4-abi", "-Icpl/src/common", "-Icpl/src",
                "-DCIC_SDK_FREE_USB", "cpl/src/bt/bt_stack.c", "cpl/src/bt/bt_rfcomm.c",
                "cpl/src/bt/bt_sdp.c", "cpl/src/bt/bt_l2cap.c")
            run(*cxx, *options, "-Icpl/src/cic", "-Icpl/src/plugin", "cpl/src/plugin/cpl_hmi.cpp", "cpl/src/plugin/CPPlugin.cpp")
            for compat in ([], ["-DAAP_COMPAT_HMI"]):
                run(*cxx, *options, *compat, "-DAAP_EXPERIMENTAL_AUTO_TRANSPORT",
                    "-Iaa/src/common", "aa/src/plugin/AAPlugin.cpp")
        print("PASS 32-bit syntax of gate, backend, pairing and both HMI variants with switch on/off")


if __name__ == "__main__":
    main()

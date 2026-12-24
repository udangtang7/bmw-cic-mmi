"""SH4 object checks and Linux user-mode tests. No target runtime or installation."""
import argparse
from pathlib import Path
from subprocess import run
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--prefix", default="sh4-linux-gnu-")
    p.add_argument("--qemu", default="qemu-sh4")
    args = p.parse_args()
    cc, cxx = args.prefix+"gcc", args.prefix+"g++"
    base = ["-m4", "-ml", "-Wa,--isa=sh4", "-Os", "-fno-builtin",
            "-ffunction-sections", "-fdata-sections", "-Wall", "-Wextra"]
    inc = ["-Icpl/src", "-Icpl/src/bt", "-Icpl/src/common", "-Icpl/src/cic",
           "-Icpl/src/plugin", "-Ishared", "-Iaa/src/libcicaa", "-Iaa/src/common"]
    bt = ["cpl/src/bt/"+name+".c" for name in ("bt_sdp", "bt_rfcomm", "bt_l2cap")]
    bt.append("cpl/src/common/cp_log.c")
    trigger = ["-DCIC_AA_HEADSET_TRIGGER"]
    switch = ["-DCIC_SINGLE_DONGLE"]
    with TemporaryDirectory(prefix="cic-sh4-") as tmp:
        def build(compiler, *flags):
            run([compiler, *base, *inc, *flags], cwd=ROOT, check=True, timeout=120)
        def obj(compiler, src, *flags):
            build(compiler, *flags, "-c", src, "-o", Path(tmp)/(Path(src).name+".o"))
        def simulate(src, *flags):
            exe = Path(tmp)/Path(src).stem
            build(cc, "-std=gnu99", "-static", "-Wl,--gc-sections", "-pthread",
                  *flags, src, "-o", exe)
            run([args.qemu, exe], check=True, cwd=tmp, timeout=40)

        # A freestanding ABI declaration check, never a linked QNX binary.
        for src in ("cpl/src/plugin/CPPlugin.cpp", "cpl/src/plugin/cpl_hmi.cpp"):
            obj(cxx, src, "-std=gnu++98", "-fPIC", "-ffreestanding", "-fno-rtti",
                "-fno-exceptions", "-fcheck-new", "-D__QNX__", *switch)
        compiler_inc = run([cc, "-print-file-name=include"], text=True, capture_output=True,
                           check=True, timeout=10).stdout.strip()
        for src in (*bt[:3], "cpl/src/bt/bt_stack.c", "aa/src/libcicaa/aa_usb_qnx.c",
                    "aa/src/libcicaa/aa_wl_bootstrap.c", "aa/src/libcicaa/cicaa.c"):
            obj(cc, src, "-std=gnu99", "-nostdinc", "-isystem", compiler_inc,
                "-Itools/radio-sh4-abi", "-D__QNX__", "-DCIC_SDK_FREE_USB", "-DCICAA_SDK_FREE",
                "-DCICAA_EXPERIMENTAL_RADIO", *trigger, *switch, "-ffreestanding", "-fPIC")
        print("PASS SH4 freestanding CarPlay, AA, USB and BT objects", flush=True)
        for mode in ([], switch):
            simulate("aa/tests/test_aa_wl_bootstrap.c", *mode, "aa/src/libcicaa/aa_wl_bootstrap.c")
        for name in ("sdp", "mux", "stack"):
            simulate("cpl/tests/test_aa_hsp_"+name+".c", *trigger, *bt)
        print("PASS Linux SH4 user-mode fixtures. No QNX or hardware access.")


if __name__ == "__main__":
    main()

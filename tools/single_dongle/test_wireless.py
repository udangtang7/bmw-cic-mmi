"""Run wireless and USB fixtures with and without the experimental options."""
from pathlib import Path
from subprocess import run
import sys
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
HERE = Path(__file__).resolve().parent
BT, AA, RADIO = "cpl/src/bt/", "aa/src/libcicaa/", "cpl/src/radio_service/"
common = ["cc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-pthread",
          "-Iaa/src/libcicaa", "-Icpl/src", "-Icpl/src/bt", "-Icpl/src/common",
          "-Icpl/src/radio_service", "-Ishared", "-ffunction-sections", "-fdata-sections"]
darwin = sys.platform == "darwin"
common += ["-D_DARWIN_C_SOURCE", "-Wl,-dead_strip"] if darwin else ["-Wl,--gc-sections"]
bt_sources = [BT+"bt_sdp.c", BT+"bt_rfcomm.c", "cpl/src/common/cp_log.c"]
stack_sources = [*bt_sources, BT+"bt_l2cap.c"]
radio_sources = [RADIO+n+".c" for n in ("cp_radio_session", "cp_byte_bridge", "cp_local_byte_io",
                                        "bt_pairing", "bt_pair_store")]
radio_sources.append("cpl/src/wireless/cp_ap_profile.c")

def main():
    with TemporaryDirectory(prefix="cic-radio-") as tmp:
        def check(path, *args):
            exe = Path(tmp) / Path(path).stem
            run([*common, *args, path, "-o", exe], check=True, cwd=ROOT, timeout=45)
            run([exe], check=True, cwd=tmp, timeout=30)
        check("aa/tests/test_aa_connection_policy.c")
        check("cpl/tests/test_radio_session.c", *radio_sources)
        for enabled in (False, True):
            print("Wireless and USB fixtures, switch", "on" if enabled else "off", flush=True)
            aa = ["-DCIC_SINGLE_DONGLE"] if enabled else []
            bt = ["-DCIC_AA_HEADSET_TRIGGER"] if enabled else []
            usb = ["-DCICAA_EXPERIMENTAL_RADIO"] if enabled else []
            if darwin:
                bt += ["-include", HERE / "darwin_cond.h"]
            check("aa/tests/test_aa_usb_devices.c", *usb, "-idirafter", "tools/radio-sh4-abi")
            check("aa/tests/test_aa_wl_bootstrap.c", *aa, AA+"aa_wl_bootstrap.c")
            check("aa/tests/test_aa_wl_worker.c", *aa, AA+"aa_wl_worker.c", AA+"aa_wl_bootstrap.c")
            check("cpl/tests/test_bt_generic_service.c", *bt, *bt_sources)
            check("cpl/tests/test_bt_service_policy.c", *bt, *stack_sources)
            check("cpl/tests/test_aa_hsp_sdp.c", *bt, BT+"bt_sdp.c")
            if enabled:
                check("cpl/tests/test_aa_hsp_mux.c", *bt, *bt_sources)
                check("cpl/tests/test_aa_hsp_stack.c", *bt, *stack_sources)

if __name__ == "__main__":
    main()

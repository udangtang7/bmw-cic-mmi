#!/usr/bin/env python3
"""SDK-free QNX SH4 RTL8821CU driver DSO, optional experimental USB transport."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from check_cic_imports import audit, info

ROOT=Path(__file__).resolve().parents[1]
C=ROOT/"cpl/src"
ABI=ROOT/"tools/radio-sh4-abi"
SOURCES=[C/"wireless/rtl8821c.c",C/"wireless/rtl8821c_tables.c",C/"bt/bt_rtl_fw.c",
         ROOT/"tools/portable-core/protocol_log.c"]
ALLOWED={"fopen","fclose","fseek","ftell","fread","snprintf","malloc","free",
         "memcpy","memset","memcmp","nanosleep"}
NAME="libcic_radio_hw.experimental.so"
USB_NAME="libcic_radio_transport.experimental.so"
USB_LIBC={"calloc","clock_gettime","memmove","pthread_cond_broadcast","pthread_cond_destroy",
          "pthread_cond_init","pthread_cond_timedwait","pthread_mutex_destroy","pthread_mutex_init",
          "pthread_mutex_lock","pthread_mutex_unlock"}
USB_IMPORTS={"usbd_abort_pipe","usbd_alloc","usbd_alloc_urb","usbd_attach","usbd_close_pipe",
             "usbd_connect","usbd_detach","usbd_device_descriptor","usbd_disconnect","usbd_free",
             "usbd_free_urb","usbd_interface_descriptor","usbd_io","usbd_open_pipe",
             "usbd_parse_descriptors","usbd_setup_bulk","usbd_setup_interrupt","usbd_setup_vendor",
             "usbd_urb_status"}

def run(*a):
    return subprocess.check_output([str(x) for x in a],text=True)

def symbols(prefix,path,dynamic=False,undefined=True):
    return {l.split()[-1] for l in run(prefix+"nm",*(["-D"] if dynamic else []),
            *(["-u"] if undefined else ["--defined-only"]),path).splitlines() if l.strip()}

def build(a):
    if a.out.exists():raise ValueError("use a new output directory")
    name=USB_NAME if a.usb_transport else NAME
    sources=SOURCES+[C/"cic/usb_rtl8821cu_qnx.c"] if a.usb_transport else SOURCES
    allowed=ALLOWED | USB_LIBC | USB_IMPORTS if a.usb_transport else ALLOWED
    if a.usb_transport and not a.baseline:raise ValueError("--baseline is required for transport")
    # Use GCC's own freestanding fixed-width types, no Linux userspace headers.
    inc=run(a.cc,"-print-file-name=include").strip()
    flags=["-m4","-ml","-Wa,--isa=sh4","-std=c99","-Os","-fPIC",
           "-ffreestanding","-fno-builtin","-fno-stack-protector","-fno-unwind-tables",
           "-fno-asynchronous-unwind-tables","-nostdinc","-isystem",inc,
           "-Wall","-Wextra","-Werror","-I"+str(ABI),"-I"+str(C/"common")]
    if a.usb_transport:flags+=["-D__QNX__","-DCIC_SDK_FREE_USB","-I"+str(C)]
    with tempfile.TemporaryDirectory() as td:
        t=Path(td);objs=[]
        for i,source in enumerate(sources):
            o=t/f"{i}.o";run(a.cc,*flags,"-c",source,"-o",o);objs.append(o)
        libgcc=run(a.cc,"-m4","-ml","-print-libgcc-file-name").strip()
        combined=t/"combined.o"
        # Link compiled compiler support when available, never stub a support routine.
        run(a.prefix+"ld","-EL","-r","-o",combined,*objs,*([libgcc] if Path(libgcc).is_file() else []))
        required=symbols(a.prefix,combined)-{"_GLOBAL_OFFSET_TABLE_"}
        if not required<=allowed:
            raise ValueError(f"unverified imports: {sorted(required-allowed)}")
        usb=required & USB_IMPORTS
        libc=required-usb
        baseline_missing=set()
        if a.usb_transport:
            baseline=info(a.baseline)
            if baseline["sha256"] != "11a37ce29df5e09a25a40422cb7e63c7e04583d74f0e8669183918800c7fbbaa":
                raise ValueError("unrecognized field AA baseline")
            if "libusbdi.so.2" not in baseline["needed"]:
                raise ValueError("baseline does not depend on libusbdi.so.2")
            baseline_missing=usb-baseline["imports"]
            if baseline_missing-{"usbd_setup_interrupt"}:
                raise ValueError(f"unexpected USB imports: {sorted(baseline_missing)}")
        def link_stub(soname,imports):
            asm=t/(soname+".S")
            asm.write_text(".text\n"+"\n".join(
                f".global {s}\n.type {s},@function\n{s}:\n trapa #0\n.size {s},.-{s}"
                for s in sorted(imports))+"\n")
            obj=t/(soname+".o")
            run(a.prefix+"as","-little","--isa=sh4","-o",obj,asm)
            run(a.prefix+"ld","-EL","-shared","--hash-style=sysv","-soname",soname,
                "-o",t/soname,obj)
            return t/soname
        stubs=[link_stub("libc.so.2",libc)]
        if usb:stubs.append(link_stub("libusbdi.so.2",usb))
        script=t/"exports.map"
        script.write_text("{global: rtl8821c_*; bt_rtl_*; "+
            ("cp_rtl_qnx_*; " if usb else "")+"local: *;};\n")
        so=t/name
        run(a.prefix+"ld","-EL","-shared","--hash-style=sysv","-z","norelro","-z","nocombreloc",
            "-z","max-page-size=4096","-z","common-page-size=4096","-z","defs","-Bsymbolic",
            "-soname",name,"--version-script",script,"-o",so,combined,*stubs)
        raw=so.read_bytes()
        if raw[:7]!=b"\x7fELF\x01\x01\x01" or struct.unpack_from("<HH",raw,16)!=(3,42) or struct.unpack_from("<I",raw,36)[0]!=9:
            raise ValueError("wrong SH4 ELF")
        dy=run(a.prefix+"readelf","-dW",so)
        if re.findall(r"\(NEEDED\).*?\[([^\]]+)\]",dy)!=(["libc.so.2","libusbdi.so.2"] if usb else ["libc.so.2"]) or "(HASH)" not in dy or any(x in dy for x in ("GNU_HASH","TEXTREL","RUNPATH","RPATH","INIT_ARRAY","RELR")):
            raise ValueError("incompatible loader metadata")
        if symbols(a.prefix,so,True)!=required:
            raise ValueError("changed imports")
        exports=symbols(a.prefix,so,True,False)
        if not {"rtl8821c_init_dir","rtl8821c_start_ap","rtl8821c_deinit",
                "bt_rtl_usb_load_dir","rtl8821c_parse_fw","bt_rtl_extract_patch"}<=exports or any(not x.startswith(("rtl8821c_","bt_rtl_","cp_rtl_qnx_") if usb else ("rtl8821c_","bt_rtl_")) for x in exports):
            raise ValueError("wrong export set")
        audited=False
        if usb:
            if not libc<=info(a.libc)["exports"]:
                raise ValueError(f"missing libc imports: {sorted(libc-info(a.libc)['exports'])}")
            if a.usb_lib:
                if info(a.usb_lib)["soname"]!="libusbdi.so.2":raise ValueError("wrong USB library SONAME")
                result=audit(so,[a.libc,a.usb_lib])
                if not result["passed"]:raise ValueError(f"target USB import audit failed: {result}")
                audited=True
            if not {"cp_rtl_qnx_open","cp_rtl_qnx_close","cp_rtl_qnx_watch_start"}<=exports:
                raise ValueError("transport exports incomplete")
        else:
            result=audit(so,[a.libc])
            if not result["passed"]:raise ValueError("actual CIC libc import audit failed")
        a.out.mkdir(parents=True)
        (a.out/name).write_bytes(raw)
        report={"sha256":hashlib.sha256(raw).hexdigest(),"size":len(raw),
            "imports":sorted(required),"exports":sorted(exports),
            "relocations":sorted(set(re.findall(r"\bR_SH_\w+",run(a.prefix+"readelf","-rW",so)))),
            "target_libc_sha256":hashlib.sha256(a.libc.read_bytes()).hexdigest(),
            "target_import_audit_passed":not bool(usb) or audited, "target_libc_import_audit_passed":True,"target_runtime_verified":False,
            "usb_transport_included":bool(usb),"usb_provider_audited":audited,
            "usb_imports_present_in_baseline":sorted(usb-baseline_missing),
            "usb_imports_not_in_baseline":sorted(baseline_missing),
            "baseline_sha256":hashlib.sha256(a.baseline.read_bytes()).hexdigest() if a.usb_transport else None,"status":"EXPERIMENTAL_NOT_FOR_DEPLOYMENT"}
        (a.out/"abi-report.json").write_text(json.dumps(report,indent=2)+"\n")
        print(json.dumps(report,indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cc",default="sh4-linux-gnu-gcc")
    p.add_argument("--prefix",default="sh4-linux-gnu-")
    p.add_argument("--libc",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    p.add_argument("--usb-transport",action="store_true")
    p.add_argument("--baseline",type=Path)
    p.add_argument("--usb-lib",type=Path,help="optional actual target libusbdi.so.2 dump for full import audit")
    build(p.parse_args())

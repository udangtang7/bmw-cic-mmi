#!/usr/bin/env python3
"""SDK-free QNX SH4 RTL8821CU low-level driver DSO; no USB attachment."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess
import tempfile
from check_cic_imports import audit

ROOT=Path(__file__).resolve().parents[1]
C=ROOT/"cpl/src"
ABI=ROOT/"tools/radio-sh4-abi"
SOURCES=[C/"wireless/rtl8821c.c",C/"wireless/rtl8821c_tables.c",C/"bt/bt_rtl_fw.c",
         ROOT/"tools/portable-core/protocol_log.c"]
ALLOWED={"fopen","fclose","fseek","ftell","fread","snprintf","malloc","free",
         "memcpy","memset","memcmp","nanosleep"}
NAME="libcic_radio_hw.experimental.so"

def run(*a):
    return subprocess.check_output([str(x) for x in a],text=True)

def symbols(prefix,path,dynamic=False,undefined=True):
    return {l.split()[-1] for l in run(prefix+"nm",*(["-D"] if dynamic else []),
            *(["-u"] if undefined else ["--defined-only"]),path).splitlines() if l.strip()}

def build(a):
    if a.out.exists():raise ValueError("use a new output directory")
    # Use GCC's own freestanding fixed-width types, no Linux userspace headers.
    inc=run(a.cc,"-print-file-name=include").strip()
    flags=["-m4","-ml","-Wa,--isa=sh4","-std=c99","-Os","-fPIC",
           "-ffreestanding","-fno-builtin","-fno-stack-protector","-fno-unwind-tables",
           "-fno-asynchronous-unwind-tables","-nostdinc","-isystem",inc,
           "-Wall","-Wextra","-Werror","-I"+str(ABI),"-I"+str(C/"common")]
    with tempfile.TemporaryDirectory() as td:
        t=Path(td);objs=[]
        for i,source in enumerate(SOURCES):
            o=t/f"{i}.o";run(a.cc,*flags,"-c",source,"-o",o);objs.append(o)
        libgcc=run(a.cc,"-m4","-ml","-print-libgcc-file-name").strip()
        combined=t/"combined.o"
        # Link compiled compiler support when available, never stub a support routine.
        run(a.prefix+"ld","-EL","-r","-o",combined,*objs,*([libgcc] if Path(libgcc).is_file() else []))
        required=symbols(a.prefix,combined)-{"_GLOBAL_OFFSET_TABLE_"}
        if not required<=ALLOWED:
            raise ValueError(f"unverified imports: {sorted(required-ALLOWED)}")
        asm=t/"stub.S";asm.write_text(".text\n"+"\n".join(
            f".global {s}\n.type {s},@function\n{s}:\n trapa #0\n.size {s},.-{s}"
            for s in sorted(required))+"\n")
        run(a.prefix+"as","-little","--isa=sh4","-o",t/"stub.o",asm)
        run(a.prefix+"ld","-EL","-shared","--hash-style=sysv","-soname","libc.so.2",
            "-o",t/"libc.so.2",t/"stub.o")
        script=t/"exports.map";script.write_text("{global: rtl8821c_*; bt_rtl_*; local: *;};\n")
        so=t/NAME
        run(a.prefix+"ld","-EL","-shared","--hash-style=sysv","-z","norelro","-z","nocombreloc",
            "-z","max-page-size=4096","-z","common-page-size=4096","-z","defs","-Bsymbolic",
            "-soname",NAME,"--version-script",script,"-o",so,combined,t/"libc.so.2")
        raw=so.read_bytes()
        if raw[:7]!=b"\x7fELF\x01\x01\x01" or struct.unpack_from("<HH",raw,16)!=(3,42) or struct.unpack_from("<I",raw,36)[0]!=9:
            raise ValueError("wrong SH4 ELF")
        dy=run(a.prefix+"readelf","-dW",so)
        if re.findall(r"\(NEEDED\).*?\[([^\]]+)\]",dy)!=["libc.so.2"] or "(HASH)" not in dy or any(x in dy for x in ("GNU_HASH","TEXTREL","RUNPATH","RPATH","INIT_ARRAY","RELR")):
            raise ValueError("incompatible loader metadata")
        if symbols(a.prefix,so,True)!=required:
            raise ValueError("changed imports")
        exports=symbols(a.prefix,so,True,False)
        if not {"rtl8821c_init_dir","rtl8821c_start_ap","rtl8821c_deinit",
                "bt_rtl_usb_load_dir","rtl8821c_parse_fw","bt_rtl_extract_patch"}<=exports or any(not x.startswith(("rtl8821c_","bt_rtl_")) for x in exports):
            raise ValueError("wrong export set")
        result=audit(so,[a.libc])
        if not result["passed"]:raise ValueError("actual CIC libc import audit failed")
        a.out.mkdir(parents=True)
        (a.out/NAME).write_bytes(raw)
        report={"sha256":hashlib.sha256(raw).hexdigest(),"size":len(raw),
            "imports":sorted(required),"exports":sorted(exports),
            "relocations":sorted(set(re.findall(r"\bR_SH_\w+",run(a.prefix+"readelf","-rW",so)))),
            "target_libc_sha256":hashlib.sha256(a.libc.read_bytes()).hexdigest(),
            "target_import_audit_passed":True,"target_runtime_verified":False,
            "usb_transport_included":False,"status":"EXPERIMENTAL_NOT_FOR_DEPLOYMENT"}
        (a.out/"abi-report.json").write_text(json.dumps(report,indent=2)+"\n")
        print(json.dumps(report,indent=2))

if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("--cc",default="sh4-linux-gnu-gcc")
    p.add_argument("--prefix",default="sh4-linux-gnu-")
    p.add_argument("--libc",type=Path,required=True)
    p.add_argument("--out",type=Path,required=True)
    build(p.parse_args())

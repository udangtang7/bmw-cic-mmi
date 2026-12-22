#!/usr/bin/env python3
"""Offline check of strong imports against the actual exported CIC libraries.
Only reads local ELF files; never executes them or modifies the head unit.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import subprocess

def info(p):
    data=p.read_bytes()
    if data[:7]!=b"\x7fELF\x01\x01\x01" or len(data)<52 or struct.unpack_from("<H",data,18)[0]!=42:
        raise ValueError(f"{p}: not a little-endian SH ELF32")
    kind=struct.unpack_from("<H",data,16)[0]
    dyn=subprocess.check_output(["readelf","-dW",str(p)],text=True)
    symbols=subprocess.check_output(["readelf","--dyn-syms","-W",str(p)],text=True)
    needed=re.findall(r"\(NEEDED\).*?\[([^\]]+)\]",dyn)
    soname=re.findall(r"\(SONAME\).*?\[([^\]]+)\]",dyn)
    imports=set();exports=set()
    for line in symbols.splitlines():
        # Num: Value Size Type Bind Vis Ndx Name
        f=line.split()
        if len(f)<8 or not f[0].endswith(":") or not f[0][:-1].isdigit():continue
        name=f[7]
        if f[6]=="UND":
            if f[4]=="GLOBAL":imports.add(name)
        elif f[4] in ("GLOBAL","WEAK") and f[5] in ("DEFAULT","PROTECTED"):
            exports.add(name)
            if "@@" in name:exports.add(name.split("@@",1)[0])
    return {"path":str(p),"sha256":hashlib.sha256(data).hexdigest(),"kind":kind,
            "needed":needed,"soname":soname[0] if soname else p.name,
            "imports":imports,"exports":exports}

def audit(candidate, libraries):
    c=info(candidate)
    by={}
    for path in libraries:
        lib=info(path)
        if lib["kind"]!=3:raise ValueError("not a shared object: "+str(path))
        key=lib["soname"]
        if key in by:raise ValueError("duplicate library SONAME: "+key)
        by[key]=lib
    queue=list(c["needed"]);seen=set();missing=set();available=set()
    while queue:
        name=queue.pop(0)
        if name in seen:continue
        seen.add(name)
        if name not in by:missing.add(name);continue
        available.update(by[name]["exports"])
        queue.extend(by[name]["needed"])
    missing_symbols=sorted(c["imports"]-available)
    return {"candidate":c["path"],"candidate_sha256":c["sha256"],
            "required_libraries":sorted(seen),"missing_libraries":sorted(missing),
            "missing_strong_imports":missing_symbols,
            "providers":[{"soname":name,"sha256":by[name]["sha256"],"path":by[name]["path"]}
                         for name in sorted(seen) if name in by],
            "passed":not missing and not missing_symbols,"runtime_verified":False}

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("candidate",type=Path)
    p.add_argument("libraries",type=Path,nargs="+")
    a=p.parse_args()
    result=audit(a.candidate,a.libraries)
    print(json.dumps(result,indent=2))
    raise SystemExit(0 if result["passed"] else 1)
if __name__=="__main__":
    main()

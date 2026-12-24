#!/usr/bin/env python3
"""Check the compiled 1123O profile registrations offline. No firmware or device."""
from hashlib import sha256
from pathlib import Path
import subprocess
from tempfile import TemporaryDirectory

ROOT = Path(__file__).resolve().parents[2]
# Canonical, sorted rows from wdijahah/bmw-cic-mmi 2026.12.19-pr2 (63fe5dd).
# These pin the shared subset even if both plugins drift in the same way.
SHARED = "a5dc20b8721f8c304641a1b1e22d53d764517ddd0d06d6310d366dc50bbf13af"
FIXES = "1c37a2c6867c05936b7900a9b6282c042d8213c616968258516c56ebb410641d"

# Walk kIbaProfiles, not just the named arrays: a missing registration or
# accidental reference to the older F30 1123S arrays must fail as well.
PROBE = r"""
#include <cassert>
#include <cstdio>
#include <cstring>
#include "iba_profiles.h"

int main() {
    unsigned found = 0;
    for (unsigned i = 0; i < IBA_N(kIbaProfiles); ++i) {
        const IbaProfile &p = kIbaProfiles[i];
        if (std::strcmp(p.name, "B1107-501-1123O (Build 38)") != 0) continue;
        ++found;
        assert(p.xlat == kXlat1123O && p.nxlat == IBA_N(kXlat1123O));
        assert(p.fix == kSigFix1123O && p.nfix == IBA_N(kSigFix1123O));
#ifdef CHECK_CARPLAY
        assert(p.pxy_delta == 0 && p.lm_slot_delta == 0);
#endif
        for (unsigned j = 0; j < p.nxlat; ++j)
            std::printf("%08lx %08lx\n", p.xlat[j].from, p.xlat[j].to);
        for (unsigned j = 0; j < p.nfix; ++j) {
            std::printf("%08lx ", p.fix[j].from);
            for (unsigned k = 0; k < sizeof p.fix[j].bytes; ++k)
                std::printf("%02x", (unsigned)p.fix[j].bytes[k]);
            std::puts("");
        }
    }
    assert(found == 1);
}
"""


def extract(plugin, binary):
    flags = ["-DCHECK_CARPLAY"] if plugin == "cpl" else []
    subprocess.run(["c++", "-std=c++98", "-I", ROOT / plugin / "src/plugin",
                    *flags, "-x", "c++", "-", "-o", binary], input=PROBE,
                   check=True, text=True, timeout=20)
    rows = subprocess.check_output([binary], text=True, timeout=10).splitlines()
    fields = [row.split() for row in rows]
    mappings = {key: value for key, value in fields if len(value) == 8}
    fixes = {key: value for key, value in fields if len(value) == 64}
    if len(rows) != len(mappings) + len(fixes) or not fixes.keys() <= mappings.keys():
        raise ValueError(f"{plugin}: duplicate, malformed or unmapped 1123O entry")
    return mappings, fixes


def digest(table):
    return sha256("".join(f"{k} {v}\n" for k, v in sorted(table.items())).encode("ascii")).hexdigest()


def check(aa, cp):
    a, af = aa
    c, cf = cp
    if len(c) != 31 or digest(c) != SHARED or len(a) != 58 or not c.items() <= a.items():
        raise ValueError("Build 38 mapping mismatch")
    if len(cf) != 2 or af != cf or digest(cf) != FIXES:
        raise ValueError("Build 38 signature correction mismatch")


def main():
    with TemporaryDirectory(prefix="cic-build38-") as temp:
        aa, cp = (extract(name, Path(temp) / name) for name in ("aa", "cpl"))
    check(aa, cp)
    # Reject a changed destination and a changed signature even when both
    # plugins otherwise register the same model and have complete row counts.
    for index, table in enumerate(cp):
        key = next(iter(table))
        bad = tuple(part.copy() for part in aa)
        value = table[key]
        bad[index][key] = value[:-1] + format(int(value[-1], 16) ^ 1, "x")
        try:
            check(bad, cp)
        except ValueError:
            continue
        raise AssertionError("accepted a corrupted Build 38 profile")
    print("PASS 1123O Build 38: 58 AA rows, 31 shared mappings, both fixes, both mutations rejected")


if __name__ == "__main__":
    main()

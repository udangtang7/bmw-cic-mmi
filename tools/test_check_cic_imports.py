"""Real SH ELF fixtures when cross compiler/binutils are available."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from check_cic_imports import audit

PREFIX=os.environ.get("SH4_PREFIX","sh4-linux-gnu-")

@unittest.skipUnless(shutil.which(PREFIX+"as") and shutil.which(PREFIX+"ld"),"SH4 tools unavailable")
class ImportAudit(unittest.TestCase):
    def test_strong_dependency(self):
        with tempfile.TemporaryDirectory() as td:
            p=Path(td)
            def make(name,text,dep=None):
                (p/"s.S").write_text(text)
                subprocess.check_call([PREFIX+"as","-little","--isa=sh4","-o",str(p/"s.o"),str(p/"s.S")])
                cmd=[PREFIX+"ld","-EL","-shared","--hash-style=sysv","-soname",name,"-o",str(p/name),str(p/"s.o")]
                if dep:cmd.append(str(dep))
                subprocess.check_call(cmd)
                return p/name
            provider=make("libfake.so.2",".text\n.global needme\n.type needme,@function\nneedme: rts\n nop\n")
            candidate=make("cic-test.so",".data\n.long needme\n",provider)
            self.assertTrue(audit(candidate,[provider])["passed"])
            self.assertEqual(audit(candidate,[])["missing_libraries"],["libfake.so.2"])
            broken=make("libfake.so.2",".text\n.global other\nother: rts\n nop\n")
            self.assertEqual(audit(candidate,[broken])["missing_strong_imports"],["needme"])
            with self.assertRaises(ValueError):audit(candidate,[broken,broken])

if __name__=="__main__":unittest.main()

"""Host tests for the SDK-free build's fail-closed checks."""
import tempfile
import unittest
from pathlib import Path

from build_sdk_free import check_imports, compare_profiles, validate_elf


class StaticCheckTests(unittest.TestCase):
    def test_allowed_imports(self):
        check_imports({"read", "_GLOBAL_OFFSET_TABLE_"}, {"read"})

    def test_unexpected_import(self):
        with self.assertRaisesRegex(ValueError, "Unapproved imports: __libc_start_main"):
            check_imports({"__libc_start_main"}, {"read"})

    def test_wrong_elf_class(self):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "bad.so"
            path.write_bytes(b"\x7fELF\x02\x01\x01" + bytes(60))
            with self.assertRaisesRegex(ValueError, "ELF32"):
                validate_elf(path, "unused", "unused", set())

    def test_wrong_sh_variant(self):
        with tempfile.TemporaryDirectory() as work:
            path = Path(work) / "bad.so"
            binary = bytearray(52)
            binary[:7] = b"\x7fELF\x01\x01\x01"
            binary[16] = 3
            binary[18] = 42
            binary[36] = 12  # SH4A
            path.write_bytes(binary)
            with self.assertRaisesRegex(ValueError, "EF_SH4"):
                validate_elf(path, "unused", "unused", set())

    def profile(self):
        return {"sha256": "ref", "imports": ["read"], "dynamic_tags": ["HASH"],
                "relocations": ["R_SH_RELATIVE"], "needed": ["libc.so.2"],
                "load_alignments": [4096], "elf_flags": 3, "entry": 0x1000,
                "program_header_types": [1, 2]}

    def test_reference_match(self):
        reference = self.profile()
        candidate = dict(reference, elf_flags=9, entry=0)
        comparison = compare_profiles(candidate, reference)
        self.assertEqual(comparison["blockers"], [])
        self.assertIn("elf_flags", comparison["review_differences"])
        self.assertFalse(comparison["runtime_verified"])

    def test_reference_rejects_new_imports(self):
        reference = self.profile()
        candidate = dict(reference, imports=["read", "unexpected"])
        self.assertIn("new imports", compare_profiles(candidate, reference)["blockers"])

    def test_reference_rejects_loader_changes(self):
        reference = self.profile()
        candidate = dict(reference, dynamic_tags=["HASH", "INIT_ARRAY"],
                         relocations=["R_SH_RELATIVE", "R_SH_IRELATIVE"],
                         load_alignments=[65536], needed=["libc.so.6"])
        self.assertEqual(set(compare_profiles(candidate, reference)["blockers"]),
                         {"new dynamic_tags", "new relocations",
                          "changed needed", "changed load_alignments"})


if __name__ == "__main__":
    unittest.main()

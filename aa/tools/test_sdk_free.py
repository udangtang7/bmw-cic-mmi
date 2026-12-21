"""Host tests for the SDK-free build's fail-closed checks."""
import tempfile
import unittest
from pathlib import Path

from build_sdk_free import check_imports, validate_elf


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


if __name__ == "__main__":
    unittest.main()

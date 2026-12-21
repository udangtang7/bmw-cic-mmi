# SDK-free SH4 build (experimental)

This is a parallel research build of the actual AAPlugin C++ source, not a
replacement for the existing QNX 6.3.2 toolchain. It requires no licensed
QNX SDK, system headers, libraries or firmware downloads. The original build
and installer remain available. The shared IbaState is now a zero-initialized
aggregate, so its global instance no longer needs a static constructor.

On Debian with the SH4 cross compiler available:

```sh
sudo apt install g++-sh4-linux-gnu binutils-sh4-linux-gnu
python3 aa/tools/build_sdk_free.py --experimental
python3 -m unittest discover -s aa/tools -p test_sdk_free.py
g++ -std=c++98 aa/tools/test_iba_state.cpp -o /tmp/test-iba-state
/tmp/test-iba-state
```

With a versioned compiler, add `--cxx sh4-linux-gnu-g++-14`. Use `--prefix`
to select a matching assembler, linker, nm and readelf. Output defaults to
`aa/out/sdk-free-experimental/`. It contains only the experimental plugin
and the static ABI report; no USB installer, runtime stubs or firmware.

## What was tested

GCC 14.2.0 and GNU binutils 2.44 compiled and linked the entire
`aa/src/plugin/AAPlugin.cpp` source on a Linux host. The resulting shared
object passed checks for ELF32 little-endian SH4, exact four library names,
SysV hash, expected plugin entry points and 20-byte pluginAppInfo descriptor,
no Linux symbol versions and no unknown imports. No CIC device was used.

Link-only trap stubs are generated from the existing provider manifest plus
explicit additional libc imports declared in the plugin. These stand-ins
do not implement any QNX function, are never copied to the output directory,
and must never be deployed. Additional libc imports are present in the official 1.1.2 release, but
provider export tables on the actual CIC still need verification.

## Compare against an existing release

The public [josemalm32 1.1.2 installer](https://github.com/josemalm32/bmw-cic-androidauto/releases/tag/1.1.2)
contains a reference plugin, SHA-256
`58012b4e3511de44de58b7502799edc0836360b42c9667610d9ab8cb7e0fa786`.
Extract only the plugin from a locally obtained release archive:

```sh
unzip -p AAPlugin-1.1.2-usb.zip AAP/AAPlugin.so > /tmp/AAPlugin-reference.so
python3 aa/tools/build_sdk_free.py --experimental --reference /tmp/AAPlugin-reference.so
```

The optional gate detects new imports, dynamic tags and relocation types and
requires matching ordered dependencies and load alignment. It reports other
header differences rather than silently treating them as compatible.

The GCC 14.2.0 build with the reference above now uses 4 KiB load alignment,
no DT_INIT_ARRAY or DT_RELACOUNT, identical dependency order and dynamic
tag set, and no new imported symbols or relocation types. Two identical
builds produced SHA-256
`99990ac3b901256b44b1688f69fab318da20463584fd8769f99c708b1709d8d6`.
Seven Python guard tests and the C++98 IbaState regression passed.

Remaining observed differences include reference EF_SH3 versus candidate
EF_SH4, reference entry point 0x303c versus zero, extra GNU_STACK program
header and different relocation counts. The SH4 compiler flag is not
forcibly relabeled as SH3. None of these differences is a loader validation.

## Before any device test

- Obtain the real provider export tables and the exact plugin version
  running on the owner's C1A unit. The public 1.1.2 release is a reference,
  not proof that this exact binary is installed in that car.
- Check C++ object layout, name mangling, calling convention and QNX-specific
  declarations against the original build and actual firmware. Static ELF
  checks are necessary, not sufficient.
- Confirm recovery/backup and a stationary test setup. Do not copy
  `AAPlugin.experimental.so` to a CIC or rename it to a production plugin
  until runtime compatibility has been established.
- The other AA components (libcicaa, cicaalive, dspload, aapsplash), CarPlay,
  DSP tools, upgrade installer and wireless transport have not been ported
  by this build. No claim is made that the entire product is SDK-free.

For now the result is a reproducible host build and a basis for comparing
the old and new toolchains, not a device-ready release.

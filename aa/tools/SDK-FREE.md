# SDK-free SH4 build (experimental)

This is a parallel research build of the actual AAPlugin C++ source, not a
replacement for the existing QNX 6.3.2 toolchain. It requires no licensed
QNX SDK, system headers, libraries or firmware downloads. The original build
and installer remain unchanged.

On Debian with the SH4 cross compiler available:

```sh
sudo apt install g++-sh4-linux-gnu binutils-sh4-linux-gnu
python3 aa/tools/build_sdk_free.py --experimental
python3 -m unittest discover -s aa/tools -p test_sdk_free.py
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
and must never be deployed. Eleven additional libc imports still need
verification against the actual QNX libc. The report lists them.

## Before any device test

- Obtain the real provider export tables and the working plugin binary from
  the owner's C1A unit or existing working installer. Compare symbol names,
  ABI, relocations, segment alignment and constructor initialization (modern
  GCC emits DT_INIT_ARRAY; old loader support is not established).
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

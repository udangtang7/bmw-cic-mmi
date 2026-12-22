# SDK-free SH4 portable protocol core (experimental)

This profile compiles actual protocol and cryptography code with GNU SH4 tools,
without QNX Momentics, a licensed SDK, or target SDK headers. It is not a
replacement for libcicaa, libcicplay or the QNX radio/USB service.

## Rebuild and test

Initialize the repository's pinned `aa/third_party/mbedtls` submodule (3.6.7,
commit `068ff080b369adfac81509f9b57b2afabaf82dc5`). With a GNU SH4 cross compiler,
matching binutils and Linux SH4 static libc installed, run:

```sh
python3 tools/build_portable_core.py --cc sh4-linux-gnu-gcc \
  --prefix sh4-linux-gnu- --qemu qemu-sh4 --out /tmp/cic-portable-core
```

The output directory must not already exist. QEMU is optional for building,
but required for CPU-level tests. The build reports imports, exports,
relocations, SHA-256 and test results in `abi-report.json`. The temporary
link-only libc import stub is discarded; it is not a runtime library.
The portable profile uses a deliberately silent logger; production logging
is unchanged.

## Verified build

GCC 14.2.0 (Debian 14.2.0-19), QEMU 10.0.13. Two builds produced the same
`libcic_protocol.experimental.so` SHA-256:

```
488f8d0a44d3af9576701d9d65396575dc6373023a1b3105488531c526f9d65b
```

14 source files, 39 exports, seven unresolved standard libc imports
(`calloc`, `free`, `memcmp`, `memcpy`, `memset`, `strcmp`, `strlen`). ELF32
little-endian SH4, SysV hash, 4 KiB load alignment, only `R_SH_JMP_SLOT` and
`R_SH_RELATIVE` relocations. No glibc symbol versions. The intended target
libc SONAME is `libc.so.2`; availability and calling conventions remain
unverified on the actual CIC.

Five Linux SH4 QEMU regression executables passed using the same combined
portable SH4 objects linked into Linux test executables:

- Real WPA2 PMK known vector, RFC3394 AES key wrap/unwrap, malformed descriptor
  and MIC rejection, M1–M4 state progression.
- AA wireless bootstrap, seven scenario groups.
- AA wireless bootstrap worker.
- Byte bridge backpressure, deadlines, revocation and local IPC (one
  unconnected AF_UNIX case skipped due to host restriction).
- AP profile and peer-bound DHCP packet tests.

The WPA2 authenticator now checks exact EAPOL key-data length and restricts
M2/M4 flags to their expected RSN pairwise phase, including empty M4 key data.
Real-phone interoperability of this stricter policy remains to be tested.

## Deployment boundary

These tests exercise SH4 instructions and portable logic, not the QNX loader,
QNX ABI, real radio hardware, HMI, USB, GAL media, audio or iDrive. No native
installation is authorized by this result. Do not copy the DSO into a working
CIC or replace the existing AAPlugin. The read-only/standalone
[CIC ABI probe](cic-sdk-free-probe.md) remains the next physical target gate.

## Real AA core TLS on emulated SH4

```sh
python3 tools/run_aa_sh4_tls_test.py --cc sh4-linux-gnu-gcc \
  --qemu qemu-sh4
```

This separate Linux SH4 regression builds the actual `aa_core.c`, video queue
and native video source with the pinned full mbedTLS configuration and the
repository's X.509 patch. An in-memory simulated phone is a real TLS server
using ephemeral OpenSSL-generated lab certificates, deterministic test entropy
and test-only trust settings; no production credential or entropy behavior is
validated. Version negotiation, TLS 1.2 and `AUTH_COMPLETE` passed with
`TLS-ECDHE-RSA-WITH-AES-256-GCM-SHA384`. No video/audio payloads, physical phone,
USB/radio transport, or QNX runtime were exercised. Requires OpenSSL and patch
in addition to the static SH4 toolchain and QEMU.

### Extended encrypted session regression

The same real SH4 TLS simulation now also passed encrypted service discovery,
input and video channel open, input binding, ping, phone-requested native
focus, HMI-requested projection return (`cicaa_project()`), and orderly
shutdown. Transport receive calls are deliberately split into at most 37-byte
chunks. This is a protocol-level exercise; no actual iDrive or reverse overlay
event, physical phone, audio playback, video decoding, QNX hardware or USB
was exercised.

For the full replacement's wired ABI and dependency gate see
[libcicaa ABI gate](libcicaa-abi-gate.md).

The QEMU build output naming bug (last test name used as the DSO filename)
was fixed. The five tests passed again and the correctly named DSO retained
the original SHA-256 shown above.

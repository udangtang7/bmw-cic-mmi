# Experimental QNX wireless build

The new radio entrypoint is in the existing libcicaa process. It passes
the radio projection transport to the existing aa_session() implementation
rather than launching a second AA protocol core. The legacy USB entrypoint
and the stock installer do not enable the experimental API.

## Host regression

`sh aa/tests/run_cicaa_radio_tests.sh`

This test links the actual libcicaa worker, bootstrap and projection runtime.
The GAL protocol core, USB and certificates are test doubles; this is not a
real Android Auto TLS/video/phone test. It checks sequential wired/wireless
sessions, concurrent-start refusal, descriptor close, independent injected TLS
entropy, entropy exhaustion, short input and bootstrap cancellation.

## Target build

```sh
python3 tools/build_wireless_qnx.py --plan
# On a builder with a verified QNX 6.3 SH4 compiler and target sysroot:
git submodule update --init --recursive
python3 tools/build_wireless_qnx.py --out build/wireless-qnx-lab
```

The latter requires QNX_HOST and QNX_TARGET (absolute paths) and the existing
ntosh-gcc-3.3.5 / ntosh-g++-3.3.5 tools. It calls GNU tools directly, not qcc
or the Momentics IDE. No QNX toolchain or SDK is distributed by this project.
MBEDTLS_DIR can point to the existing compatible mbed TLS source tree.

Output is deliberately separate from both stock USB installers. The build
requires real target link libraries, rejects unresolved references, checks
SH4 ELF class/endianness/machine/type, and marks output not for deployment.
The standalone supervisor still launches only a test client; a trusted HMI
launcher must deliver the control, projection and TLS entropy descriptors to
HmiMain before the experimental API can be activated. The TLS descriptor
must supply a separate fresh 4096-byte CSPRNG pool, never the WPA2 pool.
No random fallback is enabled for wireless TLS.

## Remaining target gates

- Actual QNX compilation/linking and imported ABI validation (including
  clock, AF_UNIX and SIGPIPE-safe socket operations on the CIC image).
- HMI launcher and entropy provisioning; no automatic reconnect/menu wiring.
- Bench validation of radio hardware, protocol/TLS, audio/video, iDrive,
  reverse overlays, cancellation and rollback before any in-car update.

The plan command and host regression ran without a QNX SDK; the real target
build has not yet run because no verified target toolchain/sysroot was
available on the development runner. Do not copy these experimental files
over a presently working AAPlugin installation.

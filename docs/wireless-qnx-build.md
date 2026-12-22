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
The experimental `cicaa_start_wireless_provider(args, source_fd)` entrypoint
now launches the supervisor from the existing libcicaa worker. QNX uses the
documented spawn() descriptor map (no fork of the multithreaded HMI); Linux
host regression uses a test-only fork/exec implementation. The helper owns
the provider and both cooperative locks, not the HMI. A private watchdog
pipe revokes the radio if HmiMain ends or cancels; no retry is automatic.
The supervisor splits 8192 fresh bytes into separate 4096-byte WPA2 and TLS
pools. Neither incomplete seed nor an absent watchdog permits radio startup.
The source must be a trusted private non-network pipe or AF_UNIX stream,
already marked close-on-exec. No random fallback is enabled for wireless TLS.
AAPlugin optionally resolves the pending cancellation API, but Connect
continues to use the USB entrypoint by default; there is no menu activation
until a trusted source and actual provider configuration are available.

QNX 6.3.2 spawn reference:
https://betas.qnx.com/developers/docs/6.3.2/neutrino/lib_ref/s/spawn.html

The same host regression now exercises the real worker, supervisor and service
with fake USB/GAL/radio. Tests cover two sequential sessions, separate entropy
markers, incomplete second pool (no hardware startup), pending cancellation
and abrupt simulated HMI death with lock release. A non-cooperative provider
is killed/reaped by the helper, and a forced cleanup latches wireless restart
refusal in libcicaa. Target descriptor mapping,
other HMI process-spawn interactions and ownership versus legacy CarPlay
remain unverified. Only a trusted lab caller may use the experimental API.

## Remaining target gates

- Actual QNX compilation/linking and imported ABI validation (including
  clock, AF_UNIX and SIGPIPE-safe socket operations on the CIC image).
- Trusted HMI menu caller, target entropy provisioning and exclusive radio ownership; no automatic reconnect/menu wiring.
- Bench validation of radio hardware, protocol/TLS, audio/video, iDrive,
  reverse overlays, cancellation and rollback before any in-car update.

The plan command and host regression ran without a QNX SDK; the real target
build has not yet run because no verified target toolchain/sysroot was
available on the development runner. Do not copy these experimental files
over a presently working AAPlugin installation.

See [SDK-free portable SH4 core](sdk-free-portable-core.md) for the actual
portable DSO build and Linux SH4 emulation results.

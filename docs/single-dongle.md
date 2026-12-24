# One adapter, manual handoff

This is a development branch based on [feature/wireless at 739b4da](https://github.com/zedspeirs-main/bmw-cic-mmi/tree/739b4da516f82ad4fed6c150b92c7e269be46f19).
The experiment is off by default. There is no installation package, verified
SH4 build or successful in-car wireless AA result from this branch.

## Build 38 and the first in-car baseline

The Korean CIC HIGH B1107-501-1123O (M11482A) has separate AA and CarPlay
profiles. The AA table contains all 58 translations needed by this older HMI.
The 31 shared translations and two signature fixes match both
[AA 1.1.4 source](https://github.com/josemalm32/bmw-cic-androidauto/tree/a0932cfcdbec76ad172826e715d955335bc6f555)
and [CarPlay pr2](https://github.com/wdijahah/bmw-cic-mmi/tree/63fe5dd98dd4b8541e465d3bde2a0494231d7f43).
The runtime fingerprint checks still apply. This change also carries the pr2
CarPlay camera, video, position and early HMI entries. It does not move AA
to the 1.1.4 loader or backport all its changes. Camera/PDC priority must still
be checked on each receiver. The reported [wireless CarPlay F30](https://github.com/wdijahah/bmw-cic-mmi/issues/151)
used Build 46. The December 16 installer lacks this Build 38 profile.

Keep original upstream test media, coding backups and recovery files separate.
The switch binaries are incompatible with an in-place 1.1.4 file swap. Check
REMOTE_HMI before installation. Voice and call audio also require the
vehicle's microphone path and SVS. The SDK-free backend omits native
microphone and speech paths. Do not use this branch as a daily driver.

## Wireless AA experiment

[Report 194](https://github.com/josemalm32/bmw-cic-androidauto/issues/194)
describes one short session on an E9x Build 43 with a T2UB Nano, not a Build
38 test. This implementation uses the described protocol sequence with the
existing standalone provider, manual code confirmation and socket pairs.
The radio remains restricted to the existing RTL8821CU devices, including
2357:013c. The provider advertises the AA UUID on channel 8 and Headset on
channel 9. It calls only the already approved, bonded phone. After fresh
authentication and encryption it queries the phone's Headset Audio Gateway
and opens a control channel. Only the separate AA channel carries projection
setup. There is no call control or SCO audio on the trigger.

The AP uses WPA2, channel 36, 192.168.50.1 and TCP 5288. The switch worker
also accepts a successful ConnectStatus immediately after the Wi-Fi info
reply. The older start-status sequence still works. The provider retains
RFCOMM while the local bootstrap socket closes. Loss of the link revokes
projection. A controller, phone or SDK mismatch can still stop this sequence.

## Intended interaction for a later bench test

1. With the adapter connected, leave phones off the USB port. Use the existing
   plugin pages. AA pairing and projection each acquire the same reservation.
2. Select **Connect** on one page. AA starts in wireless mode. When idle, use
   **Connection** (or **Use USB** on the six-button page) to select a cable
   explicitly. USB needs the matched switch backend but no Bluetooth pairing.
   Exchange a dongle for a cable only after full disconnect. Both paths hold the
   same reservation. CarPlay retains its upstream wired preference for a cabled
   iPhone. Neither page automatically starts or takes over a session.
3. Press **Disconnect** on the current page. Leaving the screen does not end
   the session. Wait for the dongle to become available before using the other
   page. There is no queued takeover, simultaneous projection or phone priority.
4. If shutdown is uncertain, stop the test. Do not delete the marker, unplug
   the adapter mid-session, or force a second receiver to start.

## What coordinates the handoff

The two HMI modules can run in one process. The existing byte-range locks
protect separate AA helper processes and cannot arbitrate between these two
callers. Each plugin therefore links its own copy of the same small C gate.
The winner of [atomic exclusive creation](https://www.qnx.com/developers/docs/6.3.2/neutrino/lib_ref/o/open.html)
holds a private ticket and the descriptor for
`/dev/shmem/cic.mmi.radio.inuse`. QNX [reports these objects as name-special](https://get.qnx.com/developers/docs/6.3.2/neutrino/user_guide/fsystems.html).
The releasing owner checks its PID, ticket address and file identity before
unlinking. A crash can leave the volatile marker until a full system restart.
This is cooperative. A legacy plugin, external launcher or manually removed
marker invalidates the guarantee. The directory and participating code must
be trusted. There is no timeout-based lock stealing.

The AA HMI joins its poller and checks backend, pairing and native display /
audio state. The backend reports unknown supervisor or pairing cleanup separately
from a stopped worker. The CarPlay poller posts a final HMI job even if no image
arrived. The HMI waits for the receiver, helpers and display / audio release.
These checks observe existing software state. They do not measure RF shutdown.

## Reproduce offline

Run `python3 tools/test_single_dongle.py` from the repository root with a host C
and C++ compiler and Python 3. The runner uses private temporary files. It tests
competing acquisitions in one process, child/copy misuse, stale ownership, AA
backend cleanup, selected AA HMI functions with substituted callbacks and the
CarPlay HMI with a fake receiver. With Clang installed, it also syntax-checks
the 32-bit declarations. No car, credentials or phone are used.

With a Linux SH4 cross compiler and qemu-sh4, run the additional isolated
tests below. They cover SH4 object generation and simulated phone transport.
The temporary identities are generated only for the local test.
Use a tested cross compiler. Optimized binaries from the tested Debian GCC
12.2 SH4 cross toolchain rejected the valid bootstrap fixture. A successful
link alone is insufficient. Run both fixtures before using any build output.

~~~sh
python3 tools/single_dongle/test_sh4.py
python3 tools/run_aa_sh4_tls_test.py --worker --single-dongle
~~~

## Development builds

All four opt-ins must be used together. The ordinary upstream build still
uses its original behavior. See [wireless QNX build prerequisites](wireless-qnx-build.md)
and the [CarPlay SDK dependencies](../cpl/README.md).

| Builder | Additional options and effect |
| --- | --- |
| `aa/tools/build_sdk_free.py` | `--experimental --auto-transport --single-dongle` links the gate into AAPlugin. |
| `tools/build_aa_backend_sh4.py` | `--single-dongle` adds the required `cicaa_switch_idle` export. It still requires the baseline and target libraries. |
| <code>tools/build_radio_process_sh4.py</code> | <code>--single-dongle</code> adds the AA headset trigger to the standalone provider only. The host builder <code>tools/build_radio_service.py</code> has the same flag. |
| `cpl/tools/build.py` | `--single-dongle` builds an isolated experimental libcicplay only, without a USB package. |

The switch build does not provision the upstream radio helpers, an authorized
phone identity or device firmware. No deployment path is provided. Verify the
loader imports against the exact target, test exclusive creation and descriptor
identity on its RAM filesystem and validate the QNX lifecycle on a spare unit
before considering a vehicle trial. Confirm each phone's first frame, audio,
iDrive, teardown and reconnect independently. Then test CP → AA → CP and
AA → CP → AA with both phones present, interrupted pairing, USB removal, stock
audio, steering-wheel controls and priority of camera / parking displays.

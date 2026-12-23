# One adapter, manual handoff

This is a development branch based on [feature/wireless at 739b4da](https://github.com/zedspeirs-main/bmw-cic-mmi/tree/739b4da516f82ad4fed6c150b92c7e269be46f19).
The experiment is off by default. There is no installation package, verified
SH4 build or successful in-car wireless AA result from this branch.

## Keep the first in-car baseline separate

The upstream [2026.12.16 release](https://github.com/wdijahah/bmw-cic-mmi/releases/tag/2026.12.16)
contains CarPlay only. In [report 151](https://github.com/wdijahah/bmw-cic-mmi/issues/151)
a December 2012 ECE F30 320d owner reported reliable **manual** wireless CarPlay
and failed automatic startup. That car had CIC HIGH with Combox, B1107-501-1123S
Build 46, DSP 2363004 and adapter 0bda:c820. The release also names the Archer
T2UB Nano. A different vehicle, regional build or dongle still needs verification.
Check the [release requirements](https://github.com/wdijahah/bmw-cic-mmi/blob/2026.12.16/FAQ.md)
including a supported CIC HIGH, coding and a separately authorized MFi identity.
Leave auto-open off for this baseline. Keep experimental files off that media.

## Intended interaction for a later bench test

1. With the adapter connected, leave phones off the USB port. Use the existing
   plugin pages. AA pairing and projection each acquire the same reservation.
2. Select **Connect** on one page. AA requires its paired wireless backend and
   refuses a wired fallback. CarPlay retains its upstream wired preference if
   an iPhone is cabled. Neither HMI may auto-start or reclaim a session.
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

## Development builds

All three opt-ins must be used together. The ordinary upstream build still
uses its original behavior. See [wireless QNX build prerequisites](wireless-qnx-build.md)
and the [CarPlay SDK dependencies](../cpl/README.md).

| Builder | Additional options and effect |
| --- | --- |
| `aa/tools/build_sdk_free.py` | `--experimental --auto-transport --single-dongle` links the gate into AAPlugin. |
| `tools/build_aa_backend_sh4.py` | `--single-dongle` adds the required `cicaa_switch_idle` export. It still requires the baseline and target libraries. |
| `cpl/tools/build.py` | `--single-dongle` builds an isolated experimental libcicplay only, without a USB package. |

The switch build does not provision the upstream radio helpers, an authorized
phone identity or device firmware. No deployment path is provided. Verify the
loader imports against the exact target, test exclusive creation and descriptor
identity on its RAM filesystem and validate the QNX lifecycle on a spare unit
before considering a vehicle trial. Confirm each phone's first frame, audio,
iDrive, teardown and reconnect independently. Then test CP → AA → CP and
AA → CP → AA with both phones present, interrupted pairing, USB removal, stock
audio, steering-wheel controls and priority of camera / parking displays.

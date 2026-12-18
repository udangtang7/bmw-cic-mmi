# Experimental wireless Android Auto (RTL8821CU)

Target: BMW E60/E61 CIC HIGH, C1A-compatible HmiMain, working wired AAPlugin; no external MMI. This branch is non-production. The normal AA and CarPlay build/installation paths are unchanged.

## Hardware baseline

The development adapter was observed on Linux as `0bda:c820` (device revision 2.00, USB 2.0 high speed). The USB configuration declares 500 mA, two Bluetooth interfaces and Wi-Fi interface 2. Linux loaded `rtw88_8821cu` plus `btusb`. This confirms enumeration, not RF operation on CIC. In the existing `cpl/src/cic/usb_rtl8821cu_qnx.c`, `is_rtl8821cu()` already accepts this VID/PID. No ID patch is needed. The TP-Link Archer T2UB Nano is the upstream tested reference; the generic ID alone is not a retail model identifier.

## Architecture and milestones

- Keep `aa/src/libcicaa/aa_core.c` and the wired `aa_usb_open` path intact. `aa_transport_t` is already a byte-stream abstraction. `aa_tcp.c` supplies its callbacks for an existing connected POSIX stream socket. It does not open a port, connect, pair or advertise anything. It is not in the CIC build yet.
- CarPlay has a userspace RTL8821CU driver, AP MLME/WPA2, lwIP, DHCP and a classic Bluetooth stack (`cpl/src/wireless`, `cpl/src/bt`, `cpl/src/net`). The high-level controller and Bluetooth discovery implement CarPlay-specific behavior, not Android Auto. Do not copy GPL-licensed CarPlay source into the PolyForm Noncommercial AA library. Investigate an independent GPL radio service with a documented, general-purpose process boundary; review licensing before distributing combined components. Keep original notices.
- Validate the phone-visible 5 GHz AP and DHCP first on the actual CIC using the existing CarPlay implementation. Record initialization, endpoint selection, AP association and DHCP logs. Establish a lawful test identity for CarPlay if testing projection. Never publish keys, credentials, VINs, MAC addresses or complete flash dumps.
- Next implement and verify AA-specific Bluetooth SDP/RFCOMM bootstrap, Wi-Fi credential provisioning, projection endpoint negotiation and connection establishment against a real Android phone. Use a secured AP and only paired/authorized peers. The existing iAP2/AirPlay pairing is not interchangeable with AA. Confirm the socket direction and framing before enabling `aa_session`.
- Evaluate QNX 6.3.x POSIX sockets (`poll`, nonblocking `fcntl`, `CLOCK_MONOTONIC`, per-socket/per-call SIGPIPE handling). Verify the radio-service process boundary can carry the byte stream; the existing lwIP sockets are not automatically OS file descriptors. If the required socket primitives are absent, implement an alternative without altering global HMI signal state. Do not enable a TCP listener or install this code until tested.
- Enforce exclusive radio/DSP ownership, explicit start/stop, timeout/reconnect, and BMW PDC/reverse priority. Keep USB AA the default. Test on a bench/parked vehicle and retain known-good installer and recovery.

## Host test (Linux)

From repository root:

```sh
cc -std=c99 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Werror -pedantic -pthread \
   -Iaa/src/libcicaa aa/src/libcicaa/aa_tcp.c aa/tests/test_aa_tcp.c -o /tmp/test_aa_tcp
/tmp/test_aa_tcp
```

The local socket-pair test covers empty receive timeout, split reads, complete transmission under partial writes, bounded backpressure, EOF, no SIGPIPE on a closed peer, and rejection of datagram sockets. It is **not** a wireless AA, QNX or automotive integration test. The sender returns a fatal error on a partially sent frame that times out; callers must end that session rather than retry its bytes. The socket belongs to the caller and must be closed after use. This milestone deliberately has no firmware or installer changes.

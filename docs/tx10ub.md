# Archer TX10UB Nano transport experiment

**Offline development only.** No installer or working access point is available
for the TX10UB. Do not connect it to the CIC for these tests. The separate
[single-adapter experiment](single-dongle.md) still targets the T2UB Nano.
Neither the Android Auto nor the CarPlay receiver starts this driver.

| Adapter | USB ID used here | Radio | Status |
| --- | --- | --- | --- |
| Archer T2UB Nano | `2357:013c` | RTL8821CU | Existing wireless CarPlay path, experimental wireless AA |
| Archer TX10UB Nano | `3625:010b` | RTL8851BU | Isolated transport and parser tests only |

A different USB ID can signify another hardware revision. Never put
`3625:010b` into the 8821CU allowlist or send 8821CU firmware to it. The AA
phone discovery code already excludes this device from accessory negotiation.

## Run on the bench

Use a C99 compiler with its symbol tool and Python 3. The optional native
probe also needs libusb-1.0 headers and library. No vehicle, phone, radio,
private files or firmware are necessary for the offline suite.

```sh
python3 tools/tx10ub/test.py
python3 tools/tx10ub/test.py --sanitize
python3 tools/test_single_dongle.py
```

For a Linux SH4 cross compiler with static libc and qemu-sh4 user emulation,
run the following on a Linux builder. The test generates freestanding SH4
objects against the project's USB declarations and runs separate **Linux**
test programs using simulated devices. It cannot verify QNX ABI compatibility
or execution on an actual head unit.

```sh
python3 tools/tx10ub/test.py --cc sh4-linux-gnu-gcc --qemu qemu-sh4
```

### Optional read-only device check

Plug a single TX10UB into the computer. The explicit opt-in below runs the
offline checks first. The final line must refer to the **device**. A synthetic
fixture line is expected even when no device is connected.

```sh
python3 tools/tx10ub/test.py --device
```

The native probe enumerates USB devices and only opens one matching
high-speed adapter. It reads the device descriptor and configuration zero,
checks the two configuration headers agree, and closes the handle. It
does not read strings, detach a kernel driver, reset, claim, set configuration,
change firmware, pair or transmit. No elevation is needed by the test suite.
If the OS denies access, stop the probe.

After a successful build the probe returns 0 for a recognized layout, 1 for
I/O failure, 2 for no match and 3 for ambiguous or unsupported hardware.
Missing development dependencies or invalid options also cause a nonzero
exit with a diagnostic. A match says nothing about Wi-Fi, Bluetooth or CIC
operation. The descriptors in the tests were reconstructed from public
information. Actual revision, endpoint intervals, SCO alternatives and
ordering still need comparison. The parser deliberately rejects variations.

If the active ID is absent, the probe also reports a cached `0bda:1a2b`
descriptor as a possible driver disk. A [Linux user](https://forums.linuxmint.com/viewtopic.php?p=2749462)
observed both IDs on one adapter. Other Realtek products share this ID, so
it cannot identify a TX10UB. The probe never opens, ejects or switches the
disk. The result stays 2. A disconnect loop does not identify its cause.

## Components under cpl/src/tx10ub

- `tx_usb` checks the 273-byte configuration. It separates HCI interface 0
  and WLAN interface 2, skips SCO, maps AX DMA queues and checks 24-bit raw
  register requests and bulk lengths. The maximum transfer is 16 KiB.
- `tx_qnx` binds two interfaces from the same device generation. One synchronous
  test worker owns both. It opens 13 pipes including both control handles,
  checks the endpoints against the cached descriptors and closes partially
  initialized devices on failure. HCI event and ACL receivers preserve partial
  frames across timeouts and retain surplus bytes. A failed transfer invalidates
  the session. Call close before re-opening. The adapter rejects ordinary WLAN
  OUT transfers requiring a trailing zero-length packet.
- `tx_bt` checks a candidate cold controller and ROM. Its transfer routine
  requires a separately verified, device-specific prepared patch from a
  caller-provided provisioning function. There is no provisioner, bundled
  firmware, automatic patching or recovery by reset. The lab tests use
  generated dummy bytes and simulated acknowledgements only.
- `tx_board` decodes selected USB board fields from a 1,216-byte physical
  WLAN bank. `tx_phy` separately decodes the 128-byte trim block at 0x580.
  Both operate on caller-provided bytes. No access to device storage is
  implemented. Keep board addresses and device captures private. An absent
  or erased calibration field must never be interpreted as transmit approval.
- `tx_packet` validates the entire aggregate before delivering Wi-Fi or
  firmware messages, rejects nonzero shifts and skips CRC/ICV failures.
  The H2C builder accounts for the four padding bytes on 512-byte boundaries.

All six source units require `CIC_TX10UB_LAB`. The runner also checks the
disabled objects for accidental exports. Production builders and USB packages
are unchanged. The fake io-usb tests cover 29 setup failures, unplug,
unexpected headers, malformed frames and cleanup. The separate fake libusb
probe covers 14 device scenarios.

## Remaining hardware work

1. Confirm the descriptors and cold HCI revision against a real sample.
   Validate QNX structure sizes, timeouts, unplug and endpoint ownership on
   a spare bench unit with a matching SDK. The current single-worker adapter
   must be serialized or replaced before starting concurrent radio threads.
2. Supply an authorized, revision-specific Bluetooth image resolver. Validate
   the actual controller replies and patch version. No fallbacks to other chips.
3. Implement and verify Wi-Fi power sequencing, CMAC-specific aligned access
   and clock handling, board reads, vendor firmware startup, DMA, data TX,
   regulatory limits, radio calibration and coexistence. The raw access
   functions and trim decoders alone cannot start the radio.
4. Validate a legal 5 GHz AP and Bluetooth concurrently, including throughput,
   shutdown and reconnects. Only then integrate with a receiver and test the
   first frame, audio, controls, parking display priority and wired fallback.

### Protocol references

- [Linux btusb device report and topology](https://github.com/torvalds/linux/commit/d9da920233ec85af8b9c87154f2721a7dc4623f5)
- [Linux rtw89 USB mapping](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/net/wireless/realtek/rtw89/rtw8851bu.c)
- [AX descriptors and board layout](https://github.com/torvalds/linux/tree/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/net/wireless/realtek/rtw89)
- [Realtek Bluetooth identification](https://github.com/torvalds/linux/blob/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/bluetooth/btrtl.c)
- [QNX synchronous USB requests](https://www.qnx.com/developers/docs/6.3.0SP3/ddk_en/usb/usbd_io.html)

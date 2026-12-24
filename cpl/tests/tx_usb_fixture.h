#ifndef CIC_TX10UB_FIXTURE_H
#define CIC_TX10UB_FIXTURE_H
#include <stdint.h>

/* Synthetic high-speed descriptors reconstructed from the interface dump in
 * https://github.com/torvalds/linux/commit/d9da920233ec85af8b9c87154f2721a7dc4623f5
 * String indices are illustrative. No private device capture or serial. */
static const uint8_t tx_usb_device_fixture[] = {
    18, 1, 0, 2, 0xef, 2, 1, 64, 0x25, 0x36, 0x0b, 0x01, 0, 0, 1, 2, 3, 1
};
#define TX_FIXTURE_SCO(alt, mps) \
    9, 4, 1, (alt), 2, 0xe0, 1, 1, 0, \
    7, 5, 0x03, 1, (mps), 0, 4, \
    7, 5, 0x83, 1, (mps), 0, 4
#define TX_FIXTURE_BULK(ep) 7, 5, (ep), 2, 0, 2, 0
static const uint8_t tx_usb_config_fixture[] = {
    9, 2, 0x11, 0x01, 3, 1, 0, 0xe0, 250,
    8, 11, 0, 2, 0xe0, 1, 1, 0, /* Bluetooth IAD */
    9, 4, 0, 0, 3, 0xe0, 1, 1, 0,
    7, 5, 0x81, 3, 16, 0, 4, /* interrupt every 8 microframes */
    TX_FIXTURE_BULK(0x02), TX_FIXTURE_BULK(0x82),
    TX_FIXTURE_SCO(0, 0), TX_FIXTURE_SCO(1, 9), TX_FIXTURE_SCO(2, 17),
    TX_FIXTURE_SCO(3, 25), TX_FIXTURE_SCO(4, 33), TX_FIXTURE_SCO(5, 49),
    TX_FIXTURE_SCO(6, 63),
    9, 4, 2, 0, 8, 0xff, 0xff, 0xff, 0,
    TX_FIXTURE_BULK(0x84), TX_FIXTURE_BULK(0x05), TX_FIXTURE_BULK(0x06),
    TX_FIXTURE_BULK(0x07), TX_FIXTURE_BULK(0x09), TX_FIXTURE_BULK(0x0a),
    TX_FIXTURE_BULK(0x0b), TX_FIXTURE_BULK(0x0c)
};
#undef TX_FIXTURE_SCO
#undef TX_FIXTURE_BULK
#endif

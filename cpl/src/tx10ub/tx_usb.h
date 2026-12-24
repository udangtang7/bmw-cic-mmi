#ifndef CIC_TX10UB_USB_H
#define CIC_TX10UB_USB_H
#include <stddef.h>
#include <stdint.h>
#ifdef CIC_TX10UB_LAB

/* Opt-in high-speed TX10UB Nano lab transport. No enumeration, binding,
 * firmware loading, or calls into the production USB stack. */
#define TX_USB_VID 0x3625u
#define TX_USB_PID 0x010bu
#define TX_USB_MAX_BULK 16384u /* CIC EHCI single-qTD ceiling */
#define TX_USB_MPS 512u
#define TX_USB_OUT_COUNT 7u

struct tx_usb_layout {
    uint8_t config, hci_if, wlan_if;
    uint8_t bt_event_in, bt_acl_in, bt_acl_out;
    uint8_t wlan_in, wlan_out[TX_USB_OUT_COUNT];
};
/* AX DMA channel numbers. The unused channels are intentionally invalid. */
enum tx_usb_queue {
    TX_USB_ACH0 = 0, TX_USB_ACH1 = 1, TX_USB_ACH2 = 2, TX_USB_ACH3 = 3,
    TX_USB_MGMT = 8, TX_USB_HIGH = 9, TX_USB_H2C = 12
};
/* Host-order fields. Backends encode setup words little-endian on the wire. */
struct tx_usb_setup {
    uint8_t request_type, request;
    uint16_t value, index, length;
};
/* All callbacks synchronous, bounded by the backend, returning bytes moved
 * or a negative error. bulk_out must honor zlp in the same submission.
 * An IN timeout with no data is reported as 0. No callback may retain a
 * buffer pointer. Only an explicitly supplied backend can perform I/O. */
struct tx_usb_io {
    void *ctx;
    int (*control)(void *, const struct tx_usb_setup *, uint8_t *data);
    int (*bulk_out)(void *, uint8_t ep, const uint8_t *data, size_t len, int zlp);
    int (*bulk_in)(void *, uint8_t ep, uint8_t *data, size_t cap);
};
struct tx_usb {
    struct tx_usb_layout layout;
    struct tx_usb_io io;
};

/* All functions return 0 on success and -1 on rejection or transfer error.
 * Parse a raw USB device descriptor and one complete raw HS configuration.
 * Open validates and copies only. Close invalidates the borrowed callbacks.
 * Serialize access. After any transfer error reopen with fresh descriptors.
 * A successful open establishes the interface layout only, not radio readiness. */
int tx_usb_parse(const uint8_t *device, size_t device_len, const uint8_t *config,
                 size_t config_len, struct tx_usb_layout *out);
int tx_usb_open(struct tx_usb *usb, const uint8_t *device, size_t device_len,
                const uint8_t *config, size_t config_len, const struct tx_usb_io *io);
void tx_usb_close(struct tx_usb *usb);
int tx_usb_bulk_endpoint(const struct tx_usb_layout *layout, enum tx_usb_queue queue,
                         uint8_t *ep);
/* read = 1 for IN, 0 for OUT. Width in bytes. No implicit address truncation. */
int tx_usb_plan(int read, uint32_t addr, size_t width, struct tx_usb_setup *out);
int tx_usb_read(struct tx_usb *usb, uint32_t addr, size_t width, uint32_t *value);
int tx_usb_write(struct tx_usb *usb, uint32_t addr, size_t width, uint32_t value);
/* Submit a complete framed WLAN TX buffer. H2C builders must include their
 * required padding before submission. An empty successful IN sets *n to 0. */
int tx_usb_send(struct tx_usb *usb, enum tx_usb_queue queue, const uint8_t *buf, size_t len);
int tx_usb_receive(struct tx_usb *usb, uint8_t *buf, size_t cap, size_t *n);
#endif /* CIC_TX10UB_LAB */
#endif

/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef CIC_TX10UB_QNX_H
#define CIC_TX10UB_QNX_H
#ifndef CIC_TX10UB_LAB
#error This transport is available only to the isolated TX10UB lab.
#endif
#include <sys/usbdi.h>
#include "tx_usb.h"
#include "../bt/bt_hci_usb.h"

/* One owner, synchronous I/O. The owner serializes use including stop, drains
 * callers before close and discards this instance after a removal or error.
 * Use only from a dedicated test worker. No production binding or installer. */
struct tx_qnx {
    struct bt_hci_usb hci;
    struct tx_usb wifi;
    struct usbd_device *dev[2];
    struct usbd_pipe *ctl[2], *in[16], *out[16];
    /* Maximum frame plus a full USB packet of lookahead per pipe. */
    uint8_t evt[257 + 16], acl[1040 + TX_USB_MPS];
    size_t evt_used, acl_used;
    int live;
};
/* Submit a new zeroed instance. Both entries must be from the same io-usb
 * generation. The borrowed connection outlives all attached interfaces. */
int tx_qnx_open(struct tx_qnx *, struct usbd_connection *,
                const usbd_device_instance_t *hci, const usbd_device_instance_t *wlan);
void tx_qnx_close(struct tx_qnx *);
#endif

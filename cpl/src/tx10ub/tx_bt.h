/* SPDX-License-Identifier: GPL-3.0-only
 * Isolated TX10UB lab component. No USB discovery or automatic patching. */
#ifndef CIC_TX_BT_H
#define CIC_TX_BT_H

#include "../bt/bt_hci_usb.h"
#ifdef CIC_TX10UB_LAB

#define TX_BT_FRAGMENT_SIZE 252u
#define TX_BT_MAX_PATCH_BYTES (256u * 1024u)
#define TX_BT_PROJECT_8851B 36u
#define TX_BT_FW_FILE "rtl_bt/rtl8851bu_fw.bin"
#define TX_BT_CONFIG_FILE "rtl_bt/rtl8851bu_config.bin"

enum tx_bt_result {
    TX_BT_OK = 0,
    TX_BT_BAD_ARGUMENT = -1,
    TX_BT_UNSUPPORTED = -2,
    TX_BT_IO = -3,
    TX_BT_BAD_REPLY = -4,
    TX_BT_UNAPPROVED = -5,
    TX_BT_BAD_PATCH = -6,
    TX_BT_VERIFY_FAILED = -7
};
struct tx_bt_identity {
    uint16_t vid, pid, manufacturer, hci_rev, lmp_subver;
    uint8_t hci_ver, lmp_ver, rom_version;
    const char *firmware_file, *optional_config_file;
};

/* The callback is the trust boundary. It must verify the device, source,
 * version, relevant controller security requirements and authorization.
 * Return zero only for the correct, already prepared download byte stream.
 * No raw firmware container, configuration assembly or trust decisions in
 * this transport. Data must remain immutable until tx_bt_download returns. */
enum tx_bt_format { TX_BT_PREPARED_8851B_V2 = 1 };
struct tx_bt_patch {
    enum tx_bt_format format;
    uint8_t project_id, eco;
    const uint8_t *data;
    size_t length;
    uint16_t expected_hci_rev, expected_lmp_subver;
};
typedef int (*tx_bt_provision_fn)(void *user, const struct tx_bt_identity *device,
                                  struct tx_bt_patch *patch);

/* Caller exclusively owns interface 0 of this exact VID/PID, before the
 * event thread starts. Bound the send callback and provisioning time.
 * No HCI Reset, drop-fw, retries, persistent writes or fallback to 8821C.
 * Unsupported warm controller or unrecognized ROM returns an error. */
int tx_bt_probe(struct bt_hci_usb *usb, uint16_t vid, uint16_t pid,
                struct tx_bt_identity *device);
int tx_bt_download(struct bt_hci_usb *usb, uint16_t vid, uint16_t pid,
                   tx_bt_provision_fn provision, void *user);
#endif
#endif

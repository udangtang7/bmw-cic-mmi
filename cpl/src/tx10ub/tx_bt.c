/* SPDX-License-Identifier: GPL-3.0-only
 * TX10UB lab. Public protocol references (no firmware bundled):
 * Linux drivers/bluetooth/btrtl.{c,h}, IC_INFO(8851B) and rtl_download_firmware;
 * Linux btusb commit d9da920233ec85af8b9c87154f2721a7dc4623f5.
 * This translation unit is intentionally inert in ordinary builds. */
#include "tx_bt.h"
#ifdef CIC_TX10UB_LAB
#include <string.h>
#include <time.h>

enum {
    VID = 0x3625, PID = 0x010b, REALTEK = 0x005d,
    READ_VERSION = 0x1001, READ_ROM = 0xfc6d, DOWNLOAD = 0xfc20,
    COMMAND_COMPLETE = 0x0e, COMMAND_MS = 1000, TRANSFER_MS = 30000
};

static uint16_t le16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((uint16_t)p[1] << 8));
}

static int now_ms(uint32_t *ms)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts))
        return -1;
    *ms = (uint32_t)ts.tv_sec * 1000u + (uint32_t)(ts.tv_nsec / 1000000L);
    return 0;
}

/* One outstanding command on a quiescent controller. Stale, malformed,
 * unsuccessful and mismatched completions abort the entire transaction. */
static int command(struct bt_hci_usb *usb, uint16_t opcode, const uint8_t *payload,
                   size_t size, uint8_t *reply, size_t reply_size, uint32_t start)
{
    uint8_t cmd[4 + TX_BT_FRAGMENT_SIZE], event[257];
    uint32_t now, remaining;
    int n;
    if (size > sizeof(cmd) - 3 || reply_size > sizeof(event) - 5)
        return TX_BT_BAD_ARGUMENT;
    cmd[0] = (uint8_t)opcode;
    cmd[1] = (uint8_t)(opcode >> 8);
    cmd[2] = (uint8_t)size;
    if (size)
        memcpy(cmd + 3, payload, size);
    if (now_ms(&now) || now - start >= TRANSFER_MS ||
        usb->send_cmd(usb, cmd, size + 3) ||
        now_ms(&now) || now - start >= TRANSFER_MS)
        return TX_BT_IO;
    remaining = TRANSFER_MS - (now - start);
    n = usb->recv_evt(usb, event, sizeof(event),
                      remaining < COMMAND_MS ? (int)remaining : COMMAND_MS);
    if (n <= 0 || now_ms(&now) || now - start >= TRANSFER_MS)
        return TX_BT_IO;
    if ((size_t)n != 5 + reply_size || event[0] != COMMAND_COMPLETE ||
        event[1] != n - 2 || !event[2] || le16(event + 3) != opcode || event[5])
        return TX_BT_BAD_REPLY;
    memcpy(reply, event + 5, reply_size);
    return TX_BT_OK;
}

int tx_bt_probe(struct bt_hci_usb *usb, uint16_t vid, uint16_t pid,
                struct tx_bt_identity *device)
{
    uint8_t ver[9], rom[2];
    uint32_t start;
    int rc;
    if (!device)
        return TX_BT_BAD_ARGUMENT;
    memset(device, 0, sizeof(*device));
    if (!usb || !usb->send_cmd || !usb->recv_evt)
        return TX_BT_BAD_ARGUMENT;
    if (vid != VID || pid != PID)
        return TX_BT_UNSUPPORTED;
    if (now_ms(&start))
        return TX_BT_IO;
    rc = command(usb, READ_VERSION, NULL, 0, ver, sizeof(ver), start);
    if (rc)
        return rc;
    if (ver[1] != 0x0c || le16(ver + 2) != 0x000b || ver[4] != 0x0c ||
        le16(ver + 5) != REALTEK || le16(ver + 7) != 0x8851)
        return TX_BT_UNSUPPORTED;
    rc = command(usb, READ_ROM, NULL, 0, rom, sizeof(rom), start);
    if (rc)
        return rc;
    /* Only ROM 0 / ECO 1 is a candidate in this lab. It still needs
     * explicit approval from the device-specific provisioning callback. */
    if (rom[1] != 0)
        return TX_BT_UNSUPPORTED;
    device->vid = vid;
    device->pid = pid;
    device->hci_ver = ver[1];
    device->hci_rev = le16(ver + 2);
    device->lmp_ver = ver[4];
    device->manufacturer = le16(ver + 5);
    device->lmp_subver = le16(ver + 7);
    device->rom_version = rom[1];
    device->firmware_file = TX_BT_FW_FILE;
    device->optional_config_file = TX_BT_CONFIG_FILE;
    return TX_BT_OK;
}

static int valid_patch(const struct tx_bt_identity *dev, const struct tx_bt_patch *p)
{
    if (p->format != TX_BT_PREPARED_8851B_V2 || p->project_id != TX_BT_PROJECT_8851B ||
        p->eco != dev->rom_version + 1u || !p->data || !p->length ||
        p->length > TX_BT_MAX_PATCH_BYTES ||
        (!p->expected_hci_rev && !p->expected_lmp_subver) ||
        (p->expected_hci_rev == dev->hci_rev && p->expected_lmp_subver == dev->lmp_subver))
        return 0;
    /* Catch an accidental file-as-patch handoff, even if mislabeled. */
    return p->length < 8 || (memcmp(p->data, "RTBTCore", 8) &&
                             memcmp(p->data, "Realtech", 8) &&
                             memcmp(p->data, "BTNIC003", 8));
}

int tx_bt_download(struct bt_hci_usb *usb, uint16_t vid, uint16_t pid,
                   tx_bt_provision_fn provision, void *user)
{
    struct tx_bt_identity id;
    struct tx_bt_patch patch = {0};
    uint8_t params[1 + TX_BT_FRAGMENT_SIZE], ack[2], ver[9], index = 0;
    uint32_t start;
    size_t off = 0;
    int rc;
    if (!provision)
        return TX_BT_BAD_ARGUMENT;
    rc = tx_bt_probe(usb, vid, pid, &id);
    if (rc)
        return rc;
    if (provision(user, &id, &patch))
        return TX_BT_UNAPPROVED;
    if (!valid_patch(&id, &patch))
        return TX_BT_BAD_PATCH;
    if (now_ms(&start))
        return TX_BT_IO;
    /* For exact multiples send a final index-only command. Index zero is
     * used once, then 1..127 repeats. Bit 7 is reserved for the last frame. */
    for (;;) {
        size_t n = patch.length - off;
        int last = n < TX_BT_FRAGMENT_SIZE;
        if (!last)
            n = TX_BT_FRAGMENT_SIZE;
        params[0] = (uint8_t)(index | (last ? 0x80u : 0u));
        if (n)
            memcpy(params + 1, patch.data + off, n);
        rc = command(usb, DOWNLOAD, params, n + 1, ack, sizeof(ack), start);
        if (rc)
            return rc;
        if (ack[1] != params[0])
            return TX_BT_BAD_REPLY;
        if (last)
            break;
        off += n;
        index = index == 127 ? 1 : (uint8_t)(index + 1);
    }
    rc = command(usb, READ_VERSION, NULL, 0, ver, sizeof(ver), start);
    if (rc)
        return rc;
    if (le16(ver + 5) != id.manufacturer || le16(ver + 2) != patch.expected_hci_rev ||
        le16(ver + 7) != patch.expected_lmp_subver)
        return TX_BT_VERIFY_FAILED;
    return TX_BT_OK;
}
#endif

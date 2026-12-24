/* SPDX-License-Identifier: GPL-3.0-only
 * Synthetic controller and test bytes only. No dongle or firmware needed. */
#include "../src/tx10ub/tx_bt.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#ifndef CIC_TX10UB_LAB
#error The TX10UB Bluetooth tests require CIC_TX10UB_LAB
#endif

enum { VID = 0x3625, PID = 0x010b };
enum fault { NORMAL, SEND_FAIL, TIMEOUT, UNPLUG, TRUNCATE, LENGTH, TYPE,
             OPCODE, ZERO_CREDITS, STATUS, ACK_INDEX, WRONG_VERSION, BAD_VENDOR,
             WRONG_HCI, WRONG_LMP, WRONG_REV, WRONG_CHIP, OTHER_ROM, WARM };
struct controller {
    struct bt_hci_usb usb;
    struct tx_bt_patch patch;
    enum fault fault;
    unsigned sends, provisioned, fragments, versions, rom_reads;
    unsigned op;
    size_t offset;
    int deny, final;
    uint8_t last_index;
};
static uint8_t pattern[TX_BT_MAX_PATCH_BYTES];

static int send_cmd(struct bt_hci_usb *usb, const uint8_t *p, size_t n)
{
    struct controller *f = (struct controller *)usb;
    assert(n >= 3 && n == 3u + p[2] && !f->op);
    ++f->sends;
    if (f->fault == SEND_FAIL)
        return -1;
    f->op = p[0] | ((unsigned)p[1] << 8);
    if (f->op == 0x1001) {
        assert(n == 3 && (!f->versions || f->final));
        ++f->versions;
    } else if (f->op == 0xfc6d) {
        assert(n == 3 && f->versions == 1 && !f->rom_reads);
        ++f->rom_reads;
    } else {
        unsigned expected = f->fragments ? 1 + (f->fragments - 1) % 127 : 0;
        assert(f->op == 0xfc20 && f->provisioned == 1 && !f->deny && !f->final);
        assert(f->versions == 1 && f->rom_reads == 1 && n >= 4 && n <= 256);
        assert(f->offset <= f->patch.length && n - 4 <= f->patch.length - f->offset);
        assert((p[3] & 127u) == expected);
        f->final = !!(p[3] & 128u);
        assert(f->final == (f->patch.length - f->offset < 252));
        assert(n - 4 == (f->final ? f->patch.length - f->offset : 252));
        assert(!memcmp(p + 4, pattern + f->offset, n - 4));
        f->offset += n - 4;
        f->last_index = p[3];
        ++f->fragments;
    }
    return 0;
}

static int recv_evt(struct bt_hci_usb *usb, uint8_t *p, size_t cap, int timeout)
{
    struct controller *f = (struct controller *)usb;
    unsigned op = f->op;
    int len = op == 0x1001 ? 14 : 7;
    assert(op && cap >= 14 && timeout > 0 && timeout <= 1000);
    f->op = 0;
    if (f->fault == TIMEOUT)
        return 0;
    if (f->fault == UNPLUG)
        return -1;
    memset(p, 0, (size_t)len);
    p[0] = f->fault == TYPE ? 0x0f : 0x0e;
    p[1] = (uint8_t)(len - (f->fault == LENGTH ? 3 : 2));
    p[2] = f->fault == ZERO_CREDITS ? 0 : 1;
    p[3] = (uint8_t)(op ^ (f->fault == OPCODE));
    p[4] = (uint8_t)(op >> 8);
    p[5] = f->fault == STATUS;
    if (op == 0x1001) {
        static const uint8_t version[] = {0x0c, 0x0b, 0, 0x0c, 0x5d, 0, 0x51, 0x88};
        memcpy(p + 6, version, sizeof version);
        if (f->fault == WRONG_HCI) p[6] ^= 1;
        if (f->fault == WRONG_REV) p[7] ^= 1;
        if (f->fault == WRONG_LMP) p[9] ^= 1;
        if (f->fault == BAD_VENDOR) p[10] ^= 1;
        if (f->fault == WRONG_CHIP) p[12] = 0x21;
        if (f->fault == WARM || (f->final && f->fault != WRONG_VERSION)) {
            p[7] = 0x34; p[8] = 0x12;
            p[12] = 0x78; p[13] = 0x56;
        }
    } else if (op == 0xfc6d) {
        p[6] = f->fault == OTHER_ROM;
    } else {
        assert(op == 0xfc20);
        p[6] = f->last_index ^ (f->fault == ACK_INDEX);
    }
    return len - (f->fault == TRUNCATE);
}

static void setup(struct controller *f, size_t length)
{
    memset(f, 0, sizeof(*f));
    f->usb.send_cmd = send_cmd;
    f->usb.recv_evt = recv_evt;
    f->patch.format = TX_BT_PREPARED_8851B_V2;
    f->patch.project_id = 36;
    f->patch.eco = 1;
    f->patch.data = pattern;
    f->patch.length = length;
    f->patch.expected_hci_rev = 0x1234;
    f->patch.expected_lmp_subver = 0x5678;
}

static int provision(void *arg, const struct tx_bt_identity *id, struct tx_bt_patch *p)
{
    struct controller *f = arg;
    assert(f->sends == 2 && f->versions == 1 && f->rom_reads == 1);
    assert(id->vid == VID && id->pid == PID && id->manufacturer == 0x5d);
    assert(id->hci_ver == 0xc && id->lmp_ver == 0xc && id->hci_rev == 0xb);
    assert(!id->rom_version && id->lmp_subver == 0x8851);
    assert(!strcmp(id->firmware_file, "rtl_bt/rtl8851bu_fw.bin"));
    assert(!strcmp(id->optional_config_file, "rtl_bt/rtl8851bu_config.bin"));
    ++f->provisioned;
    *p = f->patch;
    return f->deny;
}

static int run(struct controller *f)
{
    return tx_bt_download(&f->usb, VID, PID, provision, f);
}

static void identification(void)
{
    struct controller f;
    struct tx_bt_identity identity;
    setup(&f, 1);
    assert(tx_bt_probe(NULL, VID, PID, &identity) == TX_BT_BAD_ARGUMENT);
    assert(tx_bt_probe(&f.usb, VID, PID, NULL) == TX_BT_BAD_ARGUMENT);
    assert(tx_bt_download(&f.usb, VID, PID, NULL, NULL) == TX_BT_BAD_ARGUMENT);
    assert(tx_bt_probe(&f.usb, 0x2357, 0x013c, &identity) == TX_BT_UNSUPPORTED);
    assert(tx_bt_probe(&f.usb, VID, 0x010c, &identity) == TX_BT_UNSUPPORTED);
    assert(!f.sends && !identity.firmware_file);
    assert(tx_bt_probe(&f.usb, VID, PID, &identity) == 0);
    assert(f.sends == 2 && !f.provisioned && !f.fragments);
    for (int i = BAD_VENDOR; i <= WARM; ++i) {
        setup(&f, 1);
        f.fault = (enum fault)i;
        assert(run(&f) == TX_BT_UNSUPPORTED);
        assert(f.sends == (i == OTHER_ROM ? 2u : 1u) && !f.provisioned && !f.fragments);
    }
}

static void reject_patch(void)
{
    static const char *const raw[] = {"Realtech", "RTBTCore", "BTNIC003"};
    struct controller f;
    setup(&f, 8);
    f.deny = 1;
    assert(run(&f) == TX_BT_UNAPPROVED && f.sends == 2);
    for (unsigned i = 0; i < 11; ++i) {
        setup(&f, 8);
        switch (i) {
        case 0: f.patch.format = 0; break;
        case 1: f.patch.eco = 2; break;
        case 2: f.patch.project_id = 10; break;
        case 3: f.patch.data = NULL; break;
        case 4: f.patch.length = 0; break;
        case 5: f.patch.length = TX_BT_MAX_PATCH_BYTES + 1u; break;
        case 6: f.patch.expected_hci_rev = f.patch.expected_lmp_subver = 0; break;
        case 7: f.patch.expected_hci_rev = 11; f.patch.expected_lmp_subver = 0x8851; break;
        default: f.patch.data = (const uint8_t *)raw[i - 8]; break;
        }
        assert(run(&f) == TX_BT_BAD_PATCH && f.sends == 2 && !f.fragments);
    }
}

static void transfers(void)
{
    static const size_t lengths[] = {
        1, 251, 252, 253, 127 * 252, 128 * 252 + 1, 254 * 252,
        255 * 252, 256 * 252 + 17, TX_BT_MAX_PATCH_BYTES
    };
    struct controller f;
    for (unsigned i = 0; i < sizeof lengths / sizeof lengths[0]; ++i) {
        setup(&f, lengths[i]);
        assert(run(&f) == 0);
        assert(f.final && f.offset == lengths[i] && f.fragments == lengths[i] / 252 + 1);
        assert(f.versions == 2 && f.sends == f.fragments + 3);
    }
    for (int i = SEND_FAIL; i <= WRONG_VERSION; ++i) {
        setup(&f, 253);
        f.fault = (enum fault)i;
        if (i == WRONG_VERSION)
            assert(run(&f) == TX_BT_VERIFY_FAILED && f.versions == 2);
        else if (i == ACK_INDEX)
            assert(run(&f) == TX_BT_BAD_REPLY && f.fragments == 1 && f.versions == 1);
        else {
            assert(run(&f) == (i <= UNPLUG ? TX_BT_IO : TX_BT_BAD_REPLY));
            assert(f.sends == 1 && !f.provisioned);
        }
    }
}

int main(void)
{
    for (size_t i = 0; i < sizeof pattern; ++i)
        pattern[i] = (uint8_t)(i * 17u + 3u);
    identification();
    reject_patch();
    transfers();
    puts("PASS TX10UB BT: synthetic HCI identification, provisioning gate, fragment rollover, final index and version");
    return 0;
}

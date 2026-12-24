/* Synthetic AA phone and HCI transports. Exercise the real L2CAP, SDP and
 * RFCOMM state machines, with no controller, pairing or vehicle. */
#include "../src/bt/bt_stack.c"
#include <assert.h>

#ifndef CIC_AA_HEADSET_TRIGGER
#error This test needs CIC_AA_HEADSET_TRIGGER
#endif

static const struct bt_sdp_service aa = {
    {0x4d, 0xe1, 0x7a, 0x00, 0x52, 0xcb, 0x11, 0xe6,
     0xbd, 0xf4, 0x08, 0x00, 0x20, 0x0c, 0x9a, 0x66}, 8
};
static const uint8_t peer[] = {1, 2, 3, 4, 5, 6};
static const uint8_t peer_le[] = {6, 5, 4, 3, 2, 1};
static unsigned command, commands, packets, ready, closed;
static uint8_t last[256];
static size_t last_len;

static int fake_cmd(struct bt_hci_usb *usb, const uint8_t *p, size_t n)
{
    (void)usb;
    assert(n >= 3 && n == 3u + p[2]);
    command = le16(p);
    ++commands;
    if (command == HCI_OP_CREATE_CONN)
        assert(n == 16 && !memcmp(p + 3, peer_le, 6));
    return 0;
}

static int fake_acl(struct bt_hci_usb *usb, const uint8_t *p, size_t n)
{
    (void)usb;
    assert(n >= 8 && n <= sizeof last && le16(p) == 0x2021);
    assert(le16(p + 2) + 4u == n && le16(p + 4) + 8u == n);
    memcpy(last, p, n);
    last_len = n;
    ++packets;
    return 0;
}

static void got_stream(void *user, struct cp_stream *s, const char *mac)
{
    struct bt_stack *bt = user;
    assert(s && s == bt_rfcomm_stream(bt->rfcomm) && !strcmp(mac, bt->peer_mac));
    ++ready;
}

static void lost_stream(void *user, const char *mac)
{
    struct bt_stack *bt = user;
    assert(!strcmp(mac, bt->peer_mac));
    ++closed;
}

static void event(struct bt_stack *bt, uint8_t code, const uint8_t *p, size_t n)
{
    uint8_t e[32] = {code, (uint8_t)n};
    assert(n <= sizeof e - 2);
    memcpy(e + 2, p, n);
    handle_hci_event(bt, e, n + 2);
}

static void rx(struct bt_stack *bt, uint16_t cid, const uint8_t *p, size_t n)
{
    uint8_t b[128] = {0x21, 0x20, (uint8_t)(n + 4), 0, (uint8_t)n, 0,
                      (uint8_t)cid, (uint8_t)(cid >> 8)};
    assert(n <= sizeof b - 8);
    memcpy(b + 8, p, n);
    handle_acl_rx(bt, b, n + 8);
}

/* Accept the last outgoing L2CAP connection and configure both directions. */
static void accept_channel(struct bt_stack *bt, uint16_t psm, uint16_t cid, uint8_t remote)
{
    assert(cid >= 0x40 && cid <= 255);
    assert(last_len == 16 && le16(last + 6) == 1 && last[8] == 2);
    assert(le16(last + 12) == psm && le16(last + 14) == cid);
    uint8_t response[] = {3, last[9], 8, 0, remote, 0, (uint8_t)cid, 0, 0, 0, 0, 0};
    rx(bt, 1, response, sizeof response);
    assert(last_len == 20 && last[8] == 4 && le16(last + 12) == remote);
    uint8_t config[] = {4, 7, 4, 0, (uint8_t)cid, 0, 0, 0,
                        5, last[9], 6, 0, (uint8_t)cid, 0, 0, 0, 0, 0};
    rx(bt, 1, config, sizeof config);
    assert(le16(last + 6) == remote);
}

static void frame(struct bt_stack *bt, uint8_t dlci, uint8_t ctrl, const uint8_t *p, size_t n)
{
    uint8_t b[32] = {(uint8_t)((dlci << 2) | (ctrl == 0x73 ? 3 : 1)), ctrl, (uint8_t)(2 * n + 1)};
    assert(n <= sizeof b - 4);
    if (n) memcpy(b + 3, p, n);
    b[3 + n] = bt_rfcomm_fcs(b, ctrl == 0xef ? 2 : 3);
    rx(bt, bt->rfcomm_cid, b, 4 + n);
}

static void project(struct bt_stack *bt)
{
    uint16_t cid = bt->aa_dial_cid;
    const uint8_t hsp_pn[] = {0x81, 17, 12, 0xe0, 0, 0, 64, 0, 0, 7};
    const uint8_t hsp_msc[] = {0xe3, 5, (12 << 2) | 3, 0x8d};
    const uint8_t aa_pn[] = {0x83, 17, 17, 0xf0, 0, 0, 64, 0, 0, 7};
    const uint8_t aa_msc[] = {0xe3, 5, (17 << 2) | 3, 0x8d};
    const uint8_t disconnect[] = {6, 8, 4, 0, (uint8_t)cid, 0, 0x61, 0};
    accept_channel(bt, BT_L2CAP_PSM_RFCOMM, cid, 0x61);
    assert(bt->rfcomm && bt->rfcomm_cid == cid && !bt->aa_dial_cid);
    assert(last_len == 12 && last[9] == 0x3f); /* SABM on DLC 0 */
    frame(bt, 0, 0x73, NULL, 0);
    assert(last[9] == 0xef && last[11] == 0x83 && last[13] == 12); /* AG ch 6 */
    frame(bt, 0, 0xef, hsp_pn, sizeof hsp_pn);
    frame(bt, 12, 0x73, NULL, 0);
    frame(bt, 0, 0xef, hsp_msc, sizeof hsp_msc);
    assert(!ready && !bt->service_used);
    /* Phone opens its own AA DLC on the same multiplexer. */
    frame(bt, 0, 0xef, aa_pn, sizeof aa_pn);
    frame(bt, 17, 0x3f, NULL, 0);
    frame(bt, 0, 0xef, aa_msc, sizeof aa_msc);
    assert(ready == 1 && !closed && bt->service_used);
    rx(bt, 1, disconnect, sizeof disconnect);
    assert(closed == 1 && !bt->rfcomm && !bt->rfcomm_cid && bt->nretired == 1);
}

static void test(int stale)
{
    struct bt_stack bt;
    struct bt_hci_usb usb = {0};
    const uint8_t request[] = {99, 5, 4, 3, 2, 1, 0, 0, 0, 1};
    uint8_t connected[] = {0, 0x21, 0, 6, 5, 4, 3, 2, 1, 1, 0};
    const uint8_t auth[] = {0, 0x21, 0};
    const uint8_t enc[] = {0, 0x21, 0, 1};
    const uint8_t disconnected[] = {0, 0x21, 0, 0x13};
    uint8_t reply[] = {7, 0, 0, 0, 24, 0, 21, 0x35, 19, 0x35, 17, 0x09, 0, 4,
                       0x35, 12, 0x35, 3, 0x19, 1, 0, 0x35, 5, 0x19, 0, 3, 0x08, 6, 0};
    commands = packets = ready = closed = 0;
    memset(&bt, 0, sizeof bt);
    usb.send_cmd = fake_cmd;
    usb.send_acl = fake_acl;
    bt.usb = &usb;
    bt.cfg.user = &bt;
    bt.cfg.on_rfcomm_ready = got_stream;
    bt.cfg.on_rfcomm_closed = lost_stream;
    bt.generic_service = 1;
    bt.service = aa;
    pthread_mutex_init(&bt.cmd_lock, NULL);
    pthread_mutex_init(&bt.lock, NULL);
    pthread_mutex_init(&bt.link_lock, NULL);
    memcpy(bt.approved_peer, peer, 6);
    bt.nbonds = 1;
    memset(bt.bonds[0].addr, 99, 6); /* unrelated bond first */
    assert(bt_stack_page_bonded(&bt, 0) == -1);
    bt.nbonds = 2;
    memcpy(bt.bonds[1].addr, peer, 6);
    memset(bt.bonds[1].key, 0x35, 16);
    bt.service.channel = 7;
    assert(!aa_trigger(&bt) && bt_stack_page_bonded(&bt, 0) == -1);
    bt.service = aa;
    bt.service.uuid[0] ^= 1;
    assert(!aa_trigger(&bt) && bt_stack_page_bonded(&bt, 0) == -1);
    bt.service = aa;
    bt.bonds[1].manual_disconnect = 1;
    assert(aa_trigger(&bt) && bt_stack_page_bonded(&bt, 0) == -1);
    bt.bonds[1].manual_disconnect = 0;
    assert(bt_stack_page_bonded(&bt, 1) == -1 && !commands);
    event(&bt, HCI_EVT_CONN_REQUEST, request, sizeof request);
    assert(command == HCI_OP_REJECT_CONN);
    event(&bt, HCI_EVT_IO_CAP_REQ, peer_le, 6);
    assert(command == HCI_OP_IO_CAP_NEG_REPLY);
    event(&bt, HCI_EVT_USER_CFM_REQ, peer_le, 6);
    assert(command == HCI_OP_USER_CFM_NEG_REPLY);
    assert(!bt_stack_page_bonded(&bt, 0) && command == HCI_OP_CREATE_CONN);
    assert(bt_stack_page_bonded(&bt, 0) == -1);
    if (stale) {
        connected[0] = 4; /* page timeout: no automatic retry or rotation */
        event(&bt, HCI_EVT_CONN_COMPLETE, connected, sizeof connected);
        assert(!bt.paging && !bt.outgoing && !bt.page_at && !bt.page_fails);
        connected[0] = 0; /* phone connects later */
    }
    event(&bt, HCI_EVT_CONN_COMPLETE, connected, sizeof connected);
    assert(command == HCI_OP_AUTH_REQUESTED && !packets);
    event(&bt, HCI_EVT_ENCRYPT_CHANGE, enc, sizeof enc);
    assert(!service_peer_ready(&bt) && !bt.aa_trigger_started && !packets);
    event(&bt, HCI_EVT_AUTH_COMPLETE, auth, sizeof auth);
    assert(command == HCI_OP_SET_CONN_ENCRYPT && !service_peer_ready(&bt) && !packets);
    event(&bt, HCI_EVT_ENCRYPT_CHANGE, enc, sizeof enc);
    assert(service_peer_ready(&bt) && !bt.iap2_open_at && bt.aa_trigger_started && packets == 1);
    event(&bt, HCI_EVT_ENCRYPT_CHANGE, enc, sizeof enc);
    assert(packets == 1); /* only one query */
    accept_channel(&bt, BT_L2CAP_PSM_SDP, bt.aa_query_cid, 0x60);
    assert(last_len == 26 && last[8] == 6 && last[16] == 0x11 && last[17] == 0x12);
    reply[1] = last[9];
    reply[2] = last[10] ^ stale;
    rx(&bt, bt.aa_query_cid, reply, sizeof reply);
    assert(!bt.aa_query_cid && !bt.sdp_cid && !ready);
    if (stale) {
        assert(!bt.aa_dial_cid && !bt.target_rfcomm_ch && !bt.rfcomm);
        event(&bt, HCI_EVT_ENCRYPT_CHANGE, enc, sizeof enc);
        assert(!bt.aa_query_cid && !bt.aa_dial_cid);
    } else {
        assert(bt.aa_dial_cid && bt.target_rfcomm_ch == 6);
        project(&bt);
    }
    event(&bt, HCI_EVT_DISCONN_COMPLETE, disconnected, sizeof disconnected);
    assert(!bt.connected && !bt.l2cap && !bt.page_at && closed == ready);
    if (!stale) {
        assert(closed == 1 && bt_stack_page_bonded(&bt, 0) == -1);
        bt_rfcomm_destroy(bt.retired[0]);
    } else {
        assert(!closed);
    }
    pthread_mutex_destroy(&bt.link_lock);
    pthread_mutex_destroy(&bt.lock);
    pthread_mutex_destroy(&bt.cmd_lock);
}

int main(void)
{
    cp_log_threshold = CP_LOG_OFF;
    test(1);
    test(0);
    puts("AA opt-in bonded page, encrypted SDP, headset and projection stack tests passed");
    return 0;
}

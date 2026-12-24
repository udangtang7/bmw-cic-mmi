/* Offline Bluetooth SDP fixtures. No phone, firmware or radio. */
#include "bt_sdp.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static const struct bt_sdp_service aa = {
    {0x4d, 0xe1, 0x7a, 0x00, 0x52, 0xcb, 0x11, 0xe6,
     0xbd, 0xf4, 0x08, 0x00, 0x20, 0x0c, 0x9a, 0x66}, 8
};

static size_t search(const struct bt_sdp_service *service, uint16_t uuid, uint8_t *rsp)
{
    uint8_t q[] = {2, 0, 1, 0, 8, 0x35, 3, 0x19, 0, 0, 0, 10, 0};
    q[8] = (uint8_t)(uuid >> 8);
    q[9] = (uint8_t)uuid;
    if (!service)
        return bt_sdp_server_handle(q, sizeof(q), rsp, 256);
    return bt_sdp_server_handle_service(service, q, sizeof(q), rsp, 256);
}

static void test_isolation(void)
{
    uint8_t q[64], rsp[256], eir[26];
    struct bt_sdp_service other = aa;
    size_t n, m;
    n = bt_sdp_client_build_iap2_req(0x1234, q, sizeof(q));
    memcpy(q + 8, aa.uuid, 16);
    m = bt_sdp_server_handle_service(&aa, q, n, rsp, sizeof(rsp));
    assert(bt_sdp_client_parse_rfcomm_ch(rsp, m) == 8);
    assert(search(&aa, 0x1200, rsp) == 10 && rsp[8] == 0);
    assert(search(&aa, 0x1112, rsp) == 10 && rsp[8] == 0);
    /* CarPlay retains its iAP2 and Device ID database. */
    assert(search(NULL, 0x1108, rsp) == 10 && rsp[8] == 0);
    assert(search(NULL, 0x1200, rsp) == 14 && rsp[8] == 1);
    memcpy(q + 8, BT_UUID_IAP2_ACCESSORY, 16);
    m = bt_sdp_server_handle(q, n, rsp, sizeof(rsp));
    assert(bt_sdp_client_parse_rfcomm_ch(rsp, m) == BT_SDP_IAP2_SERVER_CH);
    /* Neither the UUID alone nor the channel alone is sufficient. */
    other.channel = 7;
    assert(search(&other, 0x1108, rsp) == 10 && rsp[8] == 0);
    assert(bt_sdp_service_eir(&other, eir, sizeof(eir)) == 18);
    other = aa;
    other.uuid[15] ^= 1;
    assert(search(&other, 0x1108, rsp) == 10 && rsp[8] == 0);
    assert(bt_sdp_service_eir(&other, eir, sizeof(eir)) == 18);
#ifndef CIC_AA_HEADSET_TRIGGER
    assert(search(&aa, 0x1108, rsp) == 10 && rsp[8] == 0);
    assert(bt_sdp_service_eir(&aa, eir, sizeof(eir)) == 18);
#endif
}

#ifdef CIC_AA_HEADSET_TRIGGER
static void test_headset(void)
{
    uint8_t rsp[256], eir[27];
    struct bt_sdp_service other = aa;
    /* Attribute request for classes, protocols and profile. */
    uint8_t q[] = {4, 0x10, 0x11, 0, 18, 0, 0, 0, 0, 1, 0,
                   0x35, 9, 0x09, 0, 1, 0x09, 0, 4, 0x09, 0, 9, 0};
    const uint8_t attrs[] = {
        0x35, 44,
        0x09, 0, 1, 0x35, 9, 0x19, 0x11, 0x08, 0x19, 0x11, 0x31, 0x19, 0x12, 0x03,
        0x09, 0, 4, 0x35, 12, 0x35, 3, 0x19, 1, 0, 0x35, 5, 0x19, 0, 3, 0x08, 9,
        0x09, 0, 9, 0x35, 8, 0x35, 6, 0x19, 0x11, 0x08, 0x09, 1, 2,
    };
    const uint8_t eir16[] = {7, 3, 0x08, 0x11, 0x31, 0x11, 3, 0x12};
    size_t n, i;
    assert(bt_sdp_aa_trigger(&aa) && !bt_sdp_aa_trigger(NULL));
    other.channel = 9;
    assert(!bt_sdp_aa_trigger(&other));
    for (i = 0; i < 16; ++i) {
        other = aa;
        other.uuid[i] ^= 1;
        assert(!bt_sdp_aa_trigger(&other));
    }
    memset(eir, 0xaa, sizeof(eir));
    assert(bt_sdp_service_eir(&aa, eir, 17) == 0);
    assert(bt_sdp_service_eir(&aa, eir, 25) == 18 && eir[18] == 0xaa);
    assert(bt_sdp_service_eir(&aa, eir, 26) == 26 && eir[26] == 0xaa);
    for (i = 0; i < 16; ++i)
        assert(eir[2 + i] == aa.uuid[15 - i]);
    assert(!memcmp(eir + 18, eir16, sizeof(eir16)));
    assert(search(&aa, 0x1131, rsp) == 14 && rsp[8] == 1);
    assert(search(&aa, 0x1203, rsp) == 14 && rsp[8] == 1);
    assert(search(&aa, 0x0003, rsp) == 18 && rsp[8] == 2 && memcmp(rsp + 9, rsp + 13, 4));
    assert(search(&aa, 0x1108, rsp) == 14 && rsp[8] == 1);
    memcpy(q + 5, rsp + 9, 4);
    n = bt_sdp_server_handle_service(&aa, q, sizeof(q), rsp, sizeof(rsp));
    assert(n == sizeof(attrs) + 8 && rsp[0] == 5 && rsp[6] == sizeof(attrs));
    assert(!memcmp(rsp + 7, attrs, sizeof(attrs)) && rsp[n - 1] == 0);
    /* An ordinary generic server has no second record. */
    n = bt_sdp_server_handle_service(&other, q, sizeof(q), rsp, sizeof(rsp));
    assert(n == 7 && rsp[0] == 1 && rsp[6] == 2);
}

static void test_gateway_client(void)
{
    const uint8_t request[] = {6, 0x12, 0x34, 0, 13, 0x35, 3, 0x19, 0x11, 0x12,
                               2, 0, 0x35, 3, 0x09, 0, 4, 0};
    const uint8_t reply[] = {
        7, 0x12, 0x34, 0, 24, 0, 21,
        0x35, 19, 0x35, 17, 0x09, 0, 4, 0x35, 12,
        0x35, 3, 0x19, 1, 0, 0x35, 5, 0x19, 0, 3, 0x08, 16, 0,
    };
    const uint8_t long_reply[] = {
        7, 0x12, 0x34, 0, 42, 0, 39,
        0x36, 0, 36, 0x36, 0, 33, 0x09, 0, 4, 0x35, 28,
        0x35, 5, 0x1a, 0, 0, 1, 0,
        0x35, 19, 0x1c, 0, 0, 0, 3, 0, 0, 0x10, 0, 0x80, 0, 0, 0x80, 0x5f, 0x9b, 0x34, 0xfb, 0x08, 30,
        0,
    };
    uint8_t buf[128];
    size_t n = sizeof(reply), i;
    assert(!bt_sdp_client_build_hsp_ag_req(0, NULL, 64));
    assert(!bt_sdp_client_build_hsp_ag_req(0x1234, buf, sizeof(request) - 1));
    assert(bt_sdp_client_build_hsp_ag_req(0x1234, buf, sizeof(request)) == sizeof(request));
    assert(!memcmp(buf, request, sizeof(request)));
    assert(bt_sdp_client_parse_hsp_ag(reply, n, 0x1234) == 16);
    assert(bt_sdp_client_parse_hsp_ag(long_reply, sizeof(long_reply), 0x1234) == 30);
    assert(bt_sdp_client_parse_hsp_ag(NULL, n, 0x1234) == -1);
    assert(bt_sdp_client_parse_hsp_ag(reply, n, 0x3412) == -1);
    for (i = 0; i < n; ++i) {
        assert(bt_sdp_client_parse_hsp_ag(reply, i, 0x1234) == -1);
        if (i == n - 2)
            continue;
        memcpy(buf, reply, n);
        buf[i] ^= 0x01;
        assert(bt_sdp_client_parse_hsp_ag(buf, n, 0x1234) == -1);
    }
    memcpy(buf, reply, n);
    for (i = 0; i <= 255; ++i) {
        buf[n - 2] = (uint8_t)i;
        assert(bt_sdp_client_parse_hsp_ag(buf, n, 0x1234) == (i > 0 && i <= 30 ? (int)i : -1));
    }
    memcpy(buf, reply, n);
    buf[13] = 0x0d; /* unrelated AdditionalProtocolDescriptorLists, not 0x0004 */
    assert(bt_sdp_client_parse_hsp_ag(buf, n, 0x1234) == -1);
    memcpy(buf, reply, n);
    buf[n - 1] = 1; buf[n] = 0; buf[4]++; /* continuation */
    assert(bt_sdp_client_parse_hsp_ag(buf, n + 1, 0x1234) == -1);
    memcpy(buf, reply, n);
    memcpy(buf + n - 1, reply + 9, 19);
    buf[4] += 19; buf[6] += 19; buf[8] += 19; buf[n + 18] = 0;
    assert(bt_sdp_client_parse_hsp_ag(buf, n + 19, 0x1234) == -1); /* two records */
    memcpy(buf, reply, n);
    memcpy(buf + n - 1, reply + 11, 17);
    buf[4] += 17; buf[6] += 17; buf[8] += 17; buf[10] += 17; buf[n + 16] = 0;
    assert(bt_sdp_client_parse_hsp_ag(buf, n + 17, 0x1234) == -1); /* duplicate attribute */
}
#endif

int main(void)
{
    test_isolation();
#ifdef CIC_AA_HEADSET_TRIGGER
    test_headset();
    test_gateway_client();
    puts("PASS AA headset SDP, strict gateway client, iAP2 and generic isolation");
#else
    puts("PASS AA headset SDP opt-out, iAP2 and generic isolation");
#endif
    return 0;
}

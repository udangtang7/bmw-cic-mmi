/* Synthetic RTL8851BU framing fixtures only. No radio captures or firmware. */
#include "../src/tx10ub/tx_packet.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

struct records {
    size_t count;
    int stop;
    struct tx10ub_rx_packet packets[2];
};

static int receive(void *arg, const struct tx10ub_rx_packet *pkt)
{
    struct records *r = arg;
    assert(r->count < 2);
    r->packets[r->count++] = *pkt;
    return r->stop;
}

static void malformed(const uint8_t *buf, size_t len)
{
    struct records r = {0};
    assert(tx10ub_parse_rx(buf, len, receive, &r) == -1);
    assert(!r.count);
}

static void test_rx(void)
{
    /* Short RXD + 3 bytes + 5 alignment bytes, long RXD + one driver-info
     * block + 5 C2H bytes. Start deliberately unaligned for SuperH. */
    static const uint8_t sample[] = {
        3,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        0x11,0x22,0x33, 0xcc,0xcc,0xcc,0xcc,0xcc,
        5,0,0x80,0x9a, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 0,0,0,0, 0,0,0,0,
        0xa1,0xa2,0xa3,0xa4,0xa5,0xa6,0xa7,0xa8,
        0xd1,0xd2,0xd3,0xd4,0xd5
    };
    uint8_t storage[1 + 128] = {0}, *p = storage + 1;
    struct records r = {0};
    size_t i;
    memcpy(p, sample, sizeof sample);
    assert(sizeof sample == 69);
    assert(tx10ub_parse_rx(p, sizeof sample, receive, &r) == 2 && r.count == 2);
    assert(r.packets[0].type == TX10UB_RX_WIFI && r.packets[0].data == p + 16);
    assert(r.packets[0].descriptor_len == 16 && r.packets[0].len == 3);
    assert(!r.packets[0].driver_info_len && !r.packets[0].mac_info_valid && !r.packets[0].shift_len);
    assert(r.packets[1].type == TX10UB_RX_C2H && r.packets[1].data == p + 64);
    assert(r.packets[1].descriptor_len == 32 && r.packets[1].len == 5);
    assert(r.packets[1].driver_info_len == 8 && r.packets[1].mac_info_valid);
    assert(r.packets[1].data[0] == 0xd1 && r.packets[1].data[4] == 0xd5);
    for (i = 0; i < sizeof sample; ++i) {
        if (i == 19 || i == 24) {
            r.count = 0;
            assert(tx10ub_parse_rx(p, i, receive, &r) == 1 && r.count == 1);
        } else {
            malformed(p, i); /* incomplete second record cannot leak the first */
        }
    }
    malformed(p, 70);
    malformed(p, 71);
    r.count = 0;
    assert(tx10ub_parse_rx(p, 72, receive, &r) == 2 && r.count == 2);
    malformed(p, 73);
    malformed(p, 88); /* zero-length trailing descriptor */
    malformed(NULL, 16);
    assert(tx10ub_parse_rx(p, 72, NULL, &r) == -1);
    for (i = 1; i <= 3; ++i) {
        p[25] = (uint8_t)(i << 6);
        malformed(p, 72); /* nonzero AX shift is unverified */
    }
    p[25] = 0;
    p[27] = 0xfa; /* driver-info size seven, long descriptor */
    malformed(p, 72);
    r.count = 0;
    assert(tx10ub_parse_rx(p, 117, receive, &r) == 2 && r.count == 2);
    assert(r.packets[1].driver_info_len == 56 && r.packets[1].data == p + 112);
    p[27] = 0x9a;
    p[24] = 0;
    malformed(p, 72);
    p[24] = 5;
    p[13] = 2; /* CRC error */
    r.count = 0;
    assert(tx10ub_parse_rx(p, 72, receive, &r) == 1 && r.packets[0].type == TX10UB_RX_C2H);
    p[24 + 13] = 4; /* ICV error */
    r.count = 0;
    assert(tx10ub_parse_rx(p, 72, receive, &r) == 0 && !r.count);
    p[13] = p[24 + 13] = 0;
    p[3] = 1; /* PPDU report is not a WLAN frame */
    assert(tx10ub_parse_rx(p, 72, receive, &r) == 1 && r.packets[0].type == TX10UB_RX_C2H);
    p[3] = 0;
    r.count = 0;
    r.stop = 1;
    assert(tx10ub_parse_rx(p, 72, receive, &r) == -2 && r.count == 1);
}

static void test_limit(void)
{
    static uint8_t p[TX10UB_PACKET_MAX + 1];
    struct records r = {0};
    p[0] = 0xf0;
    p[1] = 0x3f; /* AX short descriptor plus 16,368 bytes */
    assert(tx10ub_parse_rx(p, 16384, receive, &r) == 1);
    assert(r.packets[0].len == 16368 && r.packets[0].data == p + 16);
    malformed(p, 16383);
    malformed(p, 16385);
    malformed(p, (size_t)-1);
    p[0] = 0xff;
    malformed(p, 16384);
}

static void test_h2c(void)
{
    static const uint8_t header[] = {
        0,0,0x0c,0, 0,0,0,0, 3,0,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0, 0x12,0x34,0x56
    };
    static const uint8_t padded[] = {
        0,0,0x1c,0, 0,0,0,0, 0xec,1,0,0, 0,0,0,0,
        0,0,0,0, 0,0,0,0
    };
    static uint8_t input[16385], output[16386];
    uint8_t *p = output + 1;
    size_t i;
    memset(output, 0xcc, sizeof output);
    memcpy(p, header + 24, 3);
    assert(tx10ub_build_h2c(p, 27, p, 3, 0) == 27); /* overlapping input */
    assert(!memcmp(p, header, 27) && p[27] == 0xcc && output[0] == 0xcc);
    for (i = 0; i < sizeof input; ++i)
        input[i] = (uint8_t)(i ^ 0x5a);
    assert(tx10ub_build_h2c(p, 516, input, 488, 1) == 516);
    assert(!memcmp(p, padded, sizeof padded) && !memcmp(p + 24, input, 488));
    assert(!p[512] && !p[513] && !p[514] && !p[515] && p[516] == 0xcc);
    assert(tx10ub_build_h2c(p, 511, input, 487, 0) == 511);
    assert(tx10ub_build_h2c(p, 513, input, 489, 0) == 513);
    assert(tx10ub_build_h2c(p, 1028, input, 1000, 0) == 1028);
    assert(p[8] == 0xec && p[9] == 3 && !memcmp(p + 24, input, 1000));
    assert(tx10ub_build_h2c(p, 16384, input, 16359, 0) == 16383);
    assert(!memcmp(p + 24, input, 16359));
    memset(output, 0xcc, sizeof output);
    assert(!tx10ub_build_h2c(p, 515, input, 488, 0));
    assert(!tx10ub_build_h2c(p, 16385, input, 16360, 1)); /* padded past qTD */
    assert(!tx10ub_build_h2c(p, 16385, input, 16361, 1));
    assert(!tx10ub_build_h2c(p, (size_t)-1, input, (size_t)-1, 0));
    assert(!tx10ub_build_h2c(p, 100, input, 0, 0));
    assert(!tx10ub_build_h2c(p, 100, input, 1, 2));
    assert(!tx10ub_build_h2c(p, 100, NULL, 1, 0));
    assert(!tx10ub_build_h2c(NULL, 100, input, 1, 0));
    for (i = 0; i < sizeof output; ++i)
        assert(output[i] == 0xcc);
}

int main(void)
{
    test_rx();
    test_limit();
    test_h2c();
    puts("PASS TX10UB synthetic AX RX aggregates and H2C framing");
    return 0;
}

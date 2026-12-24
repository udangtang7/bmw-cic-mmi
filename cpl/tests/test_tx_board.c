/* SPDX-License-Identifier: GPL-3.0-only
 * Synthetic WLAN bank only. No files, hardware or real identifiers. */
#include "../src/tx10ub/tx_board.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t records[] = {
    0x05, 0x7e, 0x74, 0x29, /* XTAL is the upper byte of logical word 0x2b8 */
    0x05, 0x9d, 0x0a, 0x77, /* RFE is the lower byte of logical word 0x2ca */
    0x09, 0x18, 0x02, 0x11, 0x22, 0x33, 0x44, 0x55
};
static const uint8_t mac[] = {0x02, 0x11, 0x22, 0x33, 0x44, 0x55};

static size_t seed(uint8_t *p)
{
    memset(p, 0xff, TX_BOARD_EFUSE_SIZE);
    memcpy(p + 4, records, sizeof(records));
    return 4 + sizeof(records);
}

static void reject(const uint8_t *p, size_t n, int rc)
{
    struct tx_board got, empty = {0};
    memset(&got, 0x55, sizeof(got));
    assert(tx_board_decode(p, n, &got) == rc);
    assert(!memcmp(&got, &empty, sizeof(got)));
}

static void fields(void)
{
    uint8_t p[TX_BOARD_EFUSE_SIZE];
    struct tx_board got;
    size_t pos = seed(p);
    static const uint8_t gains[] = {
        0x05, 0xa3, 0x7f, 0x99, 0x8e, 0x99, /* OFDM +7, CCK -8 */
        0x05, 0xb8, 0xf0, 0x99, 0xff, 0x99, 0x08, 0x99
    };
    static const uint8_t edits[] = {
        0x05, 0xab, 0xff, 0, /* remove OFDM */
        0x05, 0x9d, 0x13, 0, /* replace RFE */
        0x09, 0x1d, 0x98, 0x76 /* replace middle MAC word */
    };
    assert(!tx_board_decode(p, sizeof(p), &got));
    assert(got.xtal_cap == 0x29 && got.rfe_type == 10 && !got.rx_gain_mask);
    assert(!memcmp(got.mac, mac, sizeof(mac)));
    memcpy(p + pos, gains, sizeof(gains));
    pos += sizeof(gains);
    assert(!tx_board_decode(p, sizeof(p), &got));
    assert(got.rx_gain_mask == 0x17);
    assert(got.rx_gain[TX_BOARD_2G_CCK] == -8 && got.rx_gain[TX_BOARD_2G_OFDM] == 7);
    assert(got.rx_gain[TX_BOARD_5G_LOW] == -1 && got.rx_gain[TX_BOARD_5G_MID] == 0 &&
           got.rx_gain[TX_BOARD_5G_HIGH] == 0);
    memcpy(p + pos, edits, sizeof(edits));
    assert(!tx_board_decode(p, sizeof(p), &got));
    assert(got.rx_gain_mask == 0x15 && !got.rx_gain[TX_BOARD_2G_OFDM]);
    assert(got.rfe_type == 0x13 && got.mac[2] == 0x98 && got.mac[3] == 0x76);
}

static void invalid(void)
{
    uint8_t p[TX_BOARD_EFUSE_SIZE];
    size_t i;
    seed(p);
    assert(tx_board_decode(p, sizeof(p), NULL) == -1);
    reject(NULL, sizeof(p), -1);
    for (i = 0; i < sizeof(p); ++i)
        reject(p, i, -1);
    reject(p, sizeof(p) + 1, -1);
    reject(p, SIZE_MAX, -1);
    memset(p, 0xff, sizeof(p));
    reject(p, sizeof(p), -2);
    seed(p); p[7] = 0xff; reject(p, sizeof(p), -2);
    seed(p); p[10] = 0xff; reject(p, sizeof(p), -2);
    seed(p); p[14] = 3; reject(p, sizeof(p), -2); /* multicast */
    seed(p); memset(p + 14, 0, 6); reject(p, sizeof(p), -2);
    seed(p); p[12] = 8; p[13] = 8; reject(p, sizeof(p), -2); /* PCIe alias */
    seed(p); p[13] = 0x1c; p[18] = 0xff; reject(p, sizeof(p), -2); /* absent word */
    seed(p); p[5] = 0xff; reject(p, sizeof(p), -2); /* stop on either erased byte */
}

static void boundaries(void)
{
    uint8_t p[TX_BOARD_EFUSE_SIZE];
    struct tx_board got;
    const size_t end = sizeof(p) - 4;
    size_t i = seed(p);
    /* Poison both reserved ends. Exercise the last legal logical word,
     * then fill the bank with records that select no data words. */
    memset(p, 0, 4);
    memset(p + end, 0, 4);
    p[i++] = 0x0f; p[i++] = 0xf7; p[i++] = 1; p[i++] = 2;
    while (i < end - 4) {
        p[i++] = 0;
        p[i++] = 0x0f;
    }
    p[i++] = 5; p[i++] = 0x9d; p[i++] = 0x22; p[i++] = 0x11;
    assert(i == end && !tx_board_decode(p, sizeof(p), &got));
    assert(got.rfe_type == 0x22 && !memcmp(got.mac, mac, sizeof(mac)));
    p[end - 3] = 0x99; /* a second word would cross into reserved space */
    reject(p, sizeof(p), -1);
    p[end - 3] = 0x9f; p[end - 2] = 5; p[end - 1] = 0x9d;
    reject(p, sizeof(p), -1);
    p[end - 1] = 0xff;
    assert(!tx_board_decode(p, sizeof(p), &got) && got.rfe_type == 10);
}

int main(void)
{
    fields();
    invalid();
    boundaries();
    puts("TX10UB board: synthetic WLAN fields, masks, rewrites and boundaries passed");
    return 0;
}

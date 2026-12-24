/* SPDX-License-Identifier: GPL-3.0-only
 * Offline board metadata, no device access or full logical image.
 * Layout references: rtw89/{efuse.c,rtw8851b.h,rtw8851b.c,core.h} in
 * Linux a79543c10b2022bbe6bc557a4c2f945f3b959e9e.
 */
#include "tx_board.h"
#ifdef CIC_TX10UB_LAB

enum {
    RESERVED = 4, END = TX_BOARD_EFUSE_SIZE - RESERVED, LOGICAL_SIZE = 2048,
    XTAL = 0x2b9, RFE = 0x2ca, USB_MAC = 0x488
};

/* Retain only the requested fields. Later records replace earlier words,
 * including any previously programmed gain that is subsequently erased. */
static void accept_word(struct tx_board *b, uint8_t *mac_words,
                        unsigned addr, const uint8_t *word)
{
    static const uint16_t gains[TX_BOARD_GAIN_COUNT] = {
        0x2d6, 0x2d4, 0x2d8, 0x2da, 0x2dc
    };
    unsigned i;
    if (addr == XTAL - 1) {
        b->xtal_cap = word[1];
    } else if (addr == RFE) {
        b->rfe_type = word[0];
    } else if (addr >= USB_MAC && addr < USB_MAC + 6) {
        unsigned pos = addr - USB_MAC;
        b->mac[pos] = word[0];
        b->mac[pos + 1] = word[1];
        *mac_words |= 1u << (pos / 2);
    } else {
        for (i = 0; i < TX_BOARD_GAIN_COUNT; ++i) {
            if (addr == gains[i]) {
                /* Path A is the signed upper nibble. 0xff means erased. */
                int hi = word[0] >> 4;
                b->rx_gain[i] = 0;
                b->rx_gain_mask &= ~(1u << i);
                if (word[0] != 0xff) {
                    b->rx_gain[i] = (int8_t)(hi >= 8 ? hi - 16 : hi);
                    b->rx_gain_mask |= 1u << i;
                }
                break;
            }
        }
    }
}

int tx_board_decode(const uint8_t *physical, size_t len, struct tx_board *out)
{
    struct tx_board b = {.rfe_type = 0xff, .xtal_cap = 0xff};
    size_t pos = RESERVED;
    uint8_t mac_words = 0, any = 0;
    unsigned i;
    if (!out)
        return -1;
    *out = (struct tx_board){0};
    if (!physical || len != TX_BOARD_EFUSE_SIZE)
        return -1;

    /* The first and last four bytes are outside the Wi-Fi record stream.
     * Each two-byte header selects an eight-byte logical block and up to
     * four two-byte data words. A cleared bit means the word follows. */
    while (pos < END) {
        unsigned first, second, base;
        if (END - pos < 2)
            return -1;
        first = physical[pos++];
        second = physical[pos++];
        if (first == 0xff || second == 0xff)
            break;
        base = ((first & 15u) * 16 + (second >> 4)) * 8;
        for (i = 0; i < 4; ++i) {
            unsigned addr = base + i * 2;
            if (second & (1u << i))
                continue;
            if (END - pos < 2 || addr > LOGICAL_SIZE - 2)
                return -1;
            accept_word(&b, &mac_words, addr, physical + pos);
            pos += 2;
        }
    }
    for (i = 0; i < sizeof(b.mac); ++i)
        any |= b.mac[i];
    if (b.rfe_type == 0xff || b.xtal_cap == 0xff || mac_words != 7 ||
        !any || (b.mac[0] & 1u))
        return -2;
    *out = b;
    return 0;
}
#endif /* CIC_TX10UB_LAB */

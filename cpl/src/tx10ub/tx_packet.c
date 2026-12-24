/*
 * Standalone, bounded RTL8851BU USB framing. No device access or MAC policy.
 *
 * Wire format reference: Realtek rtw89, GPL-2.0 OR BSD-3-Clause,
 * https://github.com/torvalds/linux/tree/a79543c10b2022bbe6bc557a4c2f945f3b959e9e/drivers/net/wireless/realtek/rtw89
 * rtw8851b.c selects the original AX descriptors (not v1/v2).
 * core.h, txrx.h and core.c define their fields, sizes and DMA numbering.
 * rtw8851bu.c, usb.c and usb.h define RX alignment and FWCMD padding.
 */
#ifdef CIC_TX10UB_LAB
#include "tx_packet.h"

#include <string.h>

#define AX_RX_SHORT 16u
#define AX_RX_LONG 32u
#define AX_RX_ALIGN 8u
#define AX_RX_BAD ((1u << 9) | (1u << 10)) /* word 3: CRC32 or ICV */
#define AX_PKT_SIZE_MASK 0x3fffu
#define AX_DMA_H2C 12u
#define AX_FW_DL (1u << 20)

static uint32_t read_le32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void write_le32(uint8_t *p, uint32_t word)
{
    p[0] = (uint8_t)word;
    p[1] = (uint8_t)(word >> 8);
    p[2] = (uint8_t)(word >> 16);
    p[3] = (uint8_t)(word >> 24);
}

/* Return the span of one record including any inter-record padding. */
static size_t rx_span(const uint8_t *buf, size_t remaining, struct tx10ub_rx_packet *pkt)
{
    uint32_t w0;
    size_t offset, end, aligned;
    if (remaining < AX_RX_SHORT)
        return 0;
    w0 = read_le32(buf);
    pkt->len = w0 & AX_PKT_SIZE_MASK;
    pkt->descriptor_len = (w0 >> 31) ? AX_RX_LONG : AX_RX_SHORT;
    pkt->driver_info_len = (uint8_t)(((w0 >> 28) & 7u) * 8u);
    pkt->type = (uint8_t)((w0 >> 24) & 15u);
    pkt->mac_info_valid = (uint8_t)((w0 >> 23) & 1u);
    pkt->shift_len = (uint8_t)(((w0 >> 14) & 3u) * 2u);
    /* The AX path at the pinned revision uses a zero-initialized shift.
     * Do not guess the payload offset for nonzero AX_RXD_SHIFT. */
    if (pkt->shift_len || !pkt->len)
        return 0;
    offset = pkt->descriptor_len + pkt->driver_info_len;
    if (offset > remaining || pkt->len > remaining - offset)
        return 0;
    pkt->data = buf + offset;
    end = offset + pkt->len;
    if (end == remaining)
        return end; /* final record may end exactly at the URB boundary */
    aligned = (end + AX_RX_ALIGN - 1u) & ~(AX_RX_ALIGN - 1u);
    return aligned <= remaining ? aligned : 0;
}

int tx10ub_parse_rx(const uint8_t *buf, size_t len, tx10ub_rx_fn cb, void *user)
{
    int delivered = 0;
    unsigned pass;
    if (!buf || !len || len > TX10UB_PACKET_MAX || !cb)
        return -1;
    /* Validate the complete URB before handing off even the first packet.
     * Two bounded linear passes avoid copies and per-frame allocation. */
    for (pass = 0; pass < 2; ++pass) {
        size_t pos = 0;
        while (pos < len) {
            struct tx10ub_rx_packet pkt;
            size_t span = rx_span(buf + pos, len - pos, &pkt);
            if (!span)
                return -1;
            if (pass && (pkt.type == TX10UB_RX_WIFI || pkt.type == TX10UB_RX_C2H) &&
                !(read_le32(buf + pos + 12) & AX_RX_BAD)) {
                if (cb(user, &pkt))
                    return -2;
                ++delivered;
            }
            pos += span;
        }
    }
    return delivered;
}

size_t tx10ub_build_h2c(uint8_t *out, size_t cap, const uint8_t *payload,
                        size_t len, int fw_download)
{
    size_t padding, total;
    if (!out || !payload || !len || len > TX10UB_PACKET_MAX - TX10UB_H2C_DESC_SIZE ||
        (fw_download != 0 && fw_download != 1))
        return 0;
    /* The four extra bytes count in TXPKT_SIZE as well as in the USB length. */
    padding = ((len + TX10UB_H2C_DESC_SIZE) % 512u == 0) ? 4u : 0u;
    total = TX10UB_H2C_DESC_SIZE + len + padding;
    if (total > cap || total > TX10UB_PACKET_MAX || len + padding > AX_PKT_SIZE_MASK)
        return 0;
    memmove(out + TX10UB_H2C_DESC_SIZE, payload, len);
    if (padding)
        memset(out + total - padding, 0, padding);
    memset(out, 0, TX10UB_H2C_DESC_SIZE);
    write_le32(out, (AX_DMA_H2C << 16) | (fw_download ? AX_FW_DL : 0u));
    write_le32(out + 8, (uint32_t)(len + padding));
    return total;
}
#endif /* CIC_TX10UB_LAB */

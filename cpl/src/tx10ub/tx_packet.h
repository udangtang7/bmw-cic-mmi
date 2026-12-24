/* Standalone RTL8851BU wire format for offline tests. No USB or firmware I/O. */
#ifndef TX10UB_TX_PACKET_H
#define TX10UB_TX_PACKET_H

#include <stddef.h>
#include <stdint.h>

#define TX10UB_PACKET_MAX 16384u
#define TX10UB_H2C_DESC_SIZE 24u
#define TX10UB_RX_WIFI 0u
#define TX10UB_RX_C2H 10u

struct tx10ub_rx_packet {
    const uint8_t *data;
    size_t len;
    uint8_t type;
    uint8_t descriptor_len;
    uint8_t driver_info_len;
    uint8_t shift_len; /* only zero accepted pending device traces */
    uint8_t mac_info_valid;
};

/* Both the view and its payload are borrowed for the duration of a callback.
 * Keep the input buffer immutable until parsing returns. No FCS is stripped. */
typedef int (*tx10ub_rx_fn)(void *user, const struct tx10ub_rx_packet *packet);

/* Return delivered WLAN + C2H count. Skip other types and CRC/ICV errors.
 * -1: invalid argument or malformed aggregate, no callback invoked.
 * -2: callback returned nonzero, no further deliveries. */
int tx10ub_parse_rx(const uint8_t *buf, size_t len, tx10ub_rx_fn cb, void *user);

/* Prepend an AX TXWD to an already formed H2C command or FW download chunk
 * (fw_download = 0 or 1). Allows overlapping input and output.
 * Return complete USB length, or zero without writing on invalid input. */
size_t tx10ub_build_h2c(uint8_t *out, size_t cap, const uint8_t *payload,
                        size_t len, int fw_download);

#endif

/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef CIC_TX10UB_BOARD_H
#define CIC_TX10UB_BOARD_H
#ifdef CIC_TX10UB_LAB
#include <stddef.h>
#include <stdint.h>

#define TX_BOARD_EFUSE_SIZE 1216u

enum tx_board_gain {
    TX_BOARD_2G_CCK, TX_BOARD_2G_OFDM, TX_BOARD_5G_LOW,
    TX_BOARD_5G_MID, TX_BOARD_5G_HIGH, TX_BOARD_GAIN_COUNT
};

struct tx_board {
    uint8_t rfe_type, xtal_cap, mac[6];
    int8_t rx_gain[TX_BOARD_GAIN_COUNT];
    uint8_t rx_gain_mask; /* bit i set iff rx_gain[i] is programmed */
};

/* Offline only. Pass exactly one physical RTL8851BU WLAN bank. Never supply
 * a Bluetooth bank, expanded logical map or PHY calibration block.
 * Returns 0 for decoded fields, -1 for bad arguments or malformed input,
 * -2 for missing RFE/XTAL, missing USB MAC words or invalid unicast address.
 * Failure clears out. Success does not validate calibration or enable RF. */
int tx_board_decode(const uint8_t *physical, size_t len, struct tx_board *out);
#endif
#endif

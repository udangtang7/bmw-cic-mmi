/* SPDX-License-Identifier: GPL-3.0-only */
#ifndef CIC_TX10UB_PHY_H
#define CIC_TX10UB_PHY_H
#ifdef CIC_TX10UB_LAB
#include <stddef.h>
#include <stdint.h>

#define TX_PHY_SIZE 128u
struct tx_phy_trim {
    int8_t tssi[8], compensation[5];
    uint8_t tssi_mask, compensation_mask; /* band 2 in compensation is unused */
    uint8_t has_bias, bias_2g, bias_5g;
    uint8_t has_thermal, thermal_setting, has_adc, adc_td;
};

/* Accept only the separate PHY block from 0x580. An unprogrammed field
 * never grants permission to use a default or to transmit. No device I/O. */
int tx_phy_decode(const uint8_t *block, size_t length, struct tx_phy_trim *out);
#endif
#endif

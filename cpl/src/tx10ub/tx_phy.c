/* SPDX-License-Identifier: GPL-3.0-only
 * RTL8851B path A. Layout per rtw8851b_read_phycap and core.h at
 * Linux a79543c10b2022bbe6bc557a4c2f945f3b959e9e. Offline metadata only.
 */
#include "tx_phy.h"
#ifdef CIC_TX10UB_LAB
int tx_phy_decode(const uint8_t *block, size_t length, struct tx_phy_trim *out)
{
    static const unsigned char bands[] = {0,1,3,4};
    struct tx_phy_trim t={0};
    unsigned int i;
    uint8_t v;
    if (!out) return -1;
    if (!block || length!=TX_PHY_SIZE) {
        *out=t;
        return -1;
    }
    for (i=0;i<8;i++) {
        v=block[0x56-i];
        if (v!=0xff) {
            t.tssi_mask|=1u<<i;
            t.tssi[i]=(int8_t)(v<128 ? v : (int)v-256);
        }
    }
    for (i=0;i<sizeof(bands);i++) {
        v=block[0x3b-i];
        if (v!=0xff) {
            t.compensation_mask|=1u<<bands[i];
            v&=15u;
            t.compensation[bands[i]]=(int8_t)(v<8 ? v : (int)v-16);
        }
    }
    v=block[0x5f];
    if (v!=0xff) {
        t.has_thermal=1;
        t.thermal_setting=(uint8_t)(((v&1u)<<3) | ((v>>1)&15u));
    }
    v=block[0x5e];
    if (v!=0xff) {
        t.has_bias=1;
        t.bias_2g=v&15u;
        t.bias_5g=v>>4;
    }
    v=block[0x2f];
    if (v!=0xff) {
        t.has_adc=1;
        t.adc_td=v&31u;
    }
    *out=t;
    return 0;
}
#endif

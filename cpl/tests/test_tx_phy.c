/* SPDX-License-Identifier: GPL-3.0-only */
#include "tx_phy.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void)
{
    uint8_t raw[TX_PHY_SIZE+1];
    struct tx_phy_trim t, empty={0};
    size_t i;
    memset(raw,0xff,sizeof raw);
    assert(!tx_phy_decode(raw,TX_PHY_SIZE,&t) && !memcmp(&t,&empty,sizeof t));
    assert(tx_phy_decode(NULL,TX_PHY_SIZE,&t)<0 && tx_phy_decode(raw,TX_PHY_SIZE,NULL)<0);
    for (i=0;i<=sizeof raw;i++) {
        if (i==TX_PHY_SIZE) continue;
        memset(&t,0xa5,sizeof t);
        assert(tx_phy_decode(raw,i,&t)<0 && !memcmp(&t,&empty,sizeof t));
    }
    raw[0x56]=0x80; raw[0x55]=127; raw[0x4f]=0xfe;
    raw[0x3b]=0x88; raw[0x3a]=0xf7; raw[0x39]=0x0f; raw[0x38]=0;
    raw[0x5f]=0x15; raw[0x5e]=0x4b; raw[0x2f]=0xa3;
    assert(!tx_phy_decode(raw,TX_PHY_SIZE,&t));
    assert(t.tssi_mask==0x83 && t.tssi[0]==-128 && t.tssi[1]==127 && t.tssi[7]==-2);
    assert(t.compensation_mask==0x1b && t.compensation[0]==-8 && t.compensation[1]==7);
    assert(!t.compensation[2] && t.compensation[3]==-1 && !t.compensation[4]);
    assert(t.has_thermal && t.thermal_setting==10 && t.has_adc && t.adc_td==3);
    assert(t.has_bias && t.bias_2g==11 && t.bias_5g==4);
    for (i=0;i<256;i++) {
        raw[0x5f]=raw[0x5e]=raw[0x2f]=(uint8_t)i;
        assert(!tx_phy_decode(raw,TX_PHY_SIZE,&t));
        assert(t.has_thermal==(i!=255) && t.has_bias==t.has_adc && t.has_bias==t.has_thermal);
        if (i!=255) {
            assert((unsigned)(t.bias_2g+16*t.bias_5g)==i && t.adc_td==i%32);
            assert(t.thermal_setting==((i%32)/2 | ((i%2)*8)));
        }
    }
    puts("PASS TX10UB synthetic PHY trim block, field validity and bounds");
    return 0;
}

/* Z80 flag lookup tables (SPEC-cport.md C19), built as in MAME z80.cpp. */
#include "z80flags.h"

uint8_t z80_SZ[256];
uint8_t z80_SZ_BIT[256];
uint8_t z80_SZP[256];
uint8_t z80_SZHV_inc[256];
uint8_t z80_SZHV_dec[256];

void z80flags_init(void)
{
    for (int i = 0; i < 256; i++) {
        int p = 0;
        for (int b = 0; b < 8; b++)
            p += (i >> b) & 1;
        z80_SZ[i] = (uint8_t)((i ? i & Z80_SF : Z80_ZF) | (i & (Z80_YF | Z80_XF)));
        z80_SZ_BIT[i] = (uint8_t)((i ? i & Z80_SF : Z80_ZF | Z80_PF) | (i & (Z80_YF | Z80_XF)));
        z80_SZP[i] = (uint8_t)(z80_SZ[i] | ((p & 1) ? 0 : Z80_PF));
        z80_SZHV_inc[i] = z80_SZ[i];
        if (i == 0x80) z80_SZHV_inc[i] |= Z80_VF;
        if ((i & 0x0F) == 0x00) z80_SZHV_inc[i] |= Z80_HF;
        z80_SZHV_dec[i] = (uint8_t)(z80_SZ[i] | Z80_NF);
        if (i == 0x7F) z80_SZHV_dec[i] |= Z80_VF;
        if ((i & 0x0F) == 0x0F) z80_SZHV_dec[i] |= Z80_HF;
    }
}

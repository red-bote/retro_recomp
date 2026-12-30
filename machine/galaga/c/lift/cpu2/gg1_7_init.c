/* CPU2 gg1_7_init: rst helpers (SPEC-cport.md 4.12, item 4a; lifted with
 * gg1_7_sound, which uses them: deviation D-4a-1 from the C48 module order).
 * Source: src/shared/cpu2/gg1_7_init.s. Included by c/lift/lift_all.c. */

/* rst 0x10: HL += A (8-bit add into L, carry into H) */
void l_rst10_add_a(Z80 *z)
{
    L_STEP(C2_rst10_add_a, 13, 3);
    z->a = z80_add8(z->a, z->l, &z->f);
    z->l = z->a;
    if (!L_CF) {
        L_EX(6);
        L_RET(C2_rst10_add_a + 2);
        return;
    }
    L_STEP(C2_rst10_add_a + 3, 14, 2);
    z->h = z80_inc8(z->h, &z->f);
    L_RET(C2_rst10_add_a + 4);
}

/* rst 0x08: HL += 2 * A */
void l_rst08_add_2a(Z80 *z)
{
    L_STEP(C2_rst08_add_2a, 11, 2);
    z->a = z80_add8(z->a, z->a, &z->f);
    if (!L_CF) {
        L_TAKEN(5, C2_rst10_add_a);
        L_TAIL(l_rst10_add_a, C2_rst10_add_a);
        return;
    }
    L_STEP(C2_rst08_add_2a + 3, 16, 2);
    z->h = z80_inc8(z->h, &z->f);
    L_TAIL(l_rst10_add_a, C2_rst10_add_a);
}

/* rst 0x18: B bytes of A from HL */
void l_rst18_fill(Z80 *z)
{
    for (;;) {
        L_STEP(C2_rst18_fill, 21, 3);
        L_WR(L_HL, z->a);
        L_SETHL(L_HL + 1);
        if (--z->b == 0)
            break;
        L_TAKEN(5, C2_rst18_fill);
    }
    L_STEP(C2_rst18_fill + 4, 10, 1);
    L_RET(C2_rst18_fill + 4);
}

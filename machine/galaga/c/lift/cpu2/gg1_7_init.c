/* CPU2 gg1_7_init (SPEC-cport.md 4.12): rst helpers (item 4a, lifted with
 * gg1_7_sound, which uses them: D-4a-1), RESET, NMI, cpu2_init and idle
 * (item 4b, C51-C53). Source: src/shared/cpu2/gg1_7_init.s. Included by
 * c/lift/lift_all.c. */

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

/* idle: jr idle (C52: never returns; O(1) per slice) */
void l_idle(Z80 *z)
{
    for (;;)
        L_SPIN(C2_idle, 12, 1);
}

/* init_wait_ack: wait for CPU0 to clear CPU2_ROM_STATUS (DE), NMI enable off,
 * clear 0x9A00-0x9AFF; falls into idle */
void l_init_wait_ack(Z80 *z)
{
    for (;;) {
        L_STEP(C2_init_wait_ack, 18, 3);
        L_LDDE();
        z->a = z80_and8(z->a, z->a, &z->f);
        if (L_ZF)
            break;
        L_TAKEN(5, C2_init_wait_ack);
    }
    L_STEP(C2_init_wait_ack + 4, 57, 6);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_STA(LATCH_NMION);
    L_SETHL(SND_TICK);
    L_WR(L_HL, 0x00);
    L_SETDE(SND_TICK + 1);
    L_SETBC(0x00FF);
    L_LDIR(C2_init_wait_ack + 19);
    L_FALL(l_idle);
}

/* init_sum_loop: A += (HL++) for B, then C - 1 more rounds of 256; report
 * 0xFF (sum ok) or the error code to (DE); falls into init_wait_ack */
void l_init_sum_loop(Z80 *z)
{
    for (;;) {
        L_STEP(C2_init_sum_loop, 21, 3);
        z->a = z80_add8(z->a, L_RD(L_HL), &z->f);
        L_SETHL(L_HL + 1);
        if (--z->b != 0) {
            L_TAKEN(5, C2_init_sum_loop);
            continue;
        }
        L_STEP(C2_init_sum_loop + 4, 11, 2);
        z->c = z80_dec8(z->c, &z->f);
        if (!L_ZF) {
            L_TAKEN(5, C2_init_sum_loop);
            continue;
        }
        break;
    }
    L_STEP(C2_init_sum_loop + 7, 14, 2);
    z80_cp8(z->a, 0xFF, &z->f);
    if (L_ZF) {
        L_TAKEN(5, C2_init_report);
    } else {
        L_STEP(C2_init_sum_loop + 11, 7, 1);
#if GALAGA_REVB
        z->a = 0x21;
#else
        z->a = 0x11;
#endif
    }
    L_STEP(C2_init_report, 7, 1);
    L_STDE();
    L_FALL(l_init_wait_ack);
}

/* init_wait_start: wait for CPU2_ROM_STATUS (DE) = 0; sum ROM 0x0000-0x0FFF */
void l_init_wait_start(Z80 *z)
{
    for (;;) {
        L_STEP(C2_init_wait_start, 18, 3);
        L_LDDE();
        z->a = z80_and8(z->a, z->a, &z->f);
        if (L_ZF)
            break;
        L_TAKEN(5, C2_init_wait_start);
    }
    L_STEP(C2_init_wait_start + 4, 18, 3);
    z->h = z->a;
    z->l = z->a;
    L_SETBC(0x0010);
    L_FALL(l_init_sum_loop);
}

/* cpu2_init: NMI enable on, DE = CPU2_ROM_STATUS */
void l_cpu2_init(Z80 *z)
{
    L_STEP(C2_cpu2_init, 30, 3);
    z->a = 0x01;
    L_STA(LATCH_NMION);
    L_SETDE(CPU2_ROM_STATUS);
    L_FALL(l_init_wait_start);
}

void l_RESET(Z80 *z)
{
    L_STEP(C2_RESET, 20, 2);
    z->sp = STACK_CPU2;
    L_TAIL(l_cpu2_init, C2_cpu2_init);
}

/* NMI: pulse the NMI enable latch, run sound_update (rev. B: re-entry guard
 * on SND_NMI_BUSY, nested NMI returns with retn) */
void l_NMI(Z80 *z)
{
#if GALAGA_REVB
    L_STEP(C2_NMI, 35, 4);
    L_PUSH(Z80_AF(z));
    L_LDA(SND_NMI_BUSY);
    z->a = z80_and8(z->a, z->a, &z->f);
    if (!L_ZF) {
        uint16_t af;
        L_STEP(C2_NMI + 7, 24, 3);
        af = L_POP();
        z->a = (uint8_t)(af >> 8);
        z->f = (uint8_t)af;
        L_RETN(C2_NMI + 8);
        return;
    }
    L_TAKEN(5, C2_nmi_run);
    L_STEP(C2_nmi_run, 67, 6);
    z->a = 0x01;
    L_STA(LATCH_NMION);
    L_STA(SND_NMI_BUSY);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_STA(LATCH_NMION);
    L_CALL(l_sound_update, C2_sound_update, C2_nmi_run + 15);
    L_STEP(C2_nmi_run + 15, 37, 4);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_STA(SND_NMI_BUSY);
    {
        uint16_t af = L_POP();
        z->a = (uint8_t)(af >> 8);
        z->f = (uint8_t)af;
    }
    L_RET(C2_nmi_run + 20);
#else
    L_STEP(C2_NMI, 54, 5);
    z->a = 0x01;
    L_STA(LATCH_NMION);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_STA(LATCH_NMION);
    L_CALL(l_sound_update, C2_sound_update, C2_NMI + 12);
    L_STEP(C2_NMI + 12, 10, 1);
    L_RET(C2_NMI + 12);
#endif
}

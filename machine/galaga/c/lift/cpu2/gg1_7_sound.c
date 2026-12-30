/* CPU2 gg1_7_sound (SPEC-cport.md 4.12, item 4a): sound_update and its
 * subroutines. Source: src/shared/cpu2/gg1_7_sound.s; block cycle / M1 sums
 * from `cgen.py --draft`. Included by c/lift/lift_all.c. */

void l_sound_play_a(Z80 *z);
void l_sound_play_c(Z80 *z);
void l_sound_play_d(Z80 *z);

/* inc (hl) / dec (hl) */
static inline void inc_m(Z80 *z, uint16_t a)
{
    L_WR(a, z80_inc8(L_RD(a), &z->f));
}

static inline void dec_m(Z80 *z, uint16_t a)
{
    L_WR(a, z80_dec8(L_RD(a), &z->f));
}

/* ld hl,#base; ld a,(var); add a,l; ld l,a */
static inline void hl_index(Z80 *z, uint16_t base, uint16_t var)
{
    L_SETHL(base);
    z->a = z80_add8(L_RD(var), z->l, &z->f);
    z->l = z->a;
}

/* ld a,(var); and a */
static inline void test_var(Z80 *z, uint16_t var)
{
    z->a = L_RD(var);
    z->a = z80_and8(z->a, z->a, &z->f);
}

static inline void rrca4(Z80 *z)
{
    int i;
    for (i = 0; i < 4; i++)
        z->a = z80_rrca(z->a, &z->f);
}

/* Voice select: ld a,(SND_VOICE); and a; jr z,v0; dec a; jr z,v1; ld rr,#v2;
 * jr store / v1: ld rr,#v1; jr store / v0: ld rr,#v0 (first block charged by
 * the caller) */
static uint16_t voice_sel(Z80 *z, uint16_t v0, uint16_t v1, uint16_t v2)
{
    if (L_ZF) {
        L_EX(5);
        L_STEP(10, 1);
        return v0;
    }
    L_STEP(11, 2);
    z->a = z80_dec8(z->a, &z->f);
    if (L_ZF) {
        L_EX(5);
        L_STEP(22, 2);
        return v1;
    }
    L_STEP(22, 2);
    return v2;
}

void l_sound_reset(Z80 *z)
{
    L_STEP(40, 4);
    L_SETHL(SND_TICK);
    L_WR(L_HL, 0x00);
    L_SETDE(SND_TICK + 1);
    L_SETBC(0x00FF);
    L_LDIR(C2_sound_reset + 11);
    L_STEP(20, 2);
    z->sp = STACK_CPU2;
    L_RET(C2_sound_reset + 16);
}

void l_voice_off(Z80 *z)
{
    L_STEP(24, 3);
    test_var(z, SND_VOICE);
    L_SETHL(voice_sel(z, SND_V0_VOL, SND_V1_VOL, SND_V2_VOL));
    L_STEP(40, 4);
    L_WR(L_HL, 0x00);
    z->a = 0x01;
    L_WR(SND_STREAM_END, z->a);
    L_RET(C2_voff_store + 7);
}

/* ldir the stream header, voice frequency and volume of the current note */
void l_stream_step(Z80 *z)
{
    L_STEP(76, 8);
    hl_index(z, SND_TICK, SND_ENTRY);
    inc_m(z, L_HL);
    z->a = L_RD(SND_ENTRY);
    L_SETHL(C2_stream_table);
    L_CALL(l_rst08_add_2a, C2_stream_step + 0x10);
    L_STEP(44, 6);
    z->e = L_RD(L_HL);
    L_SETHL(L_HL + 1);
    z->d = L_RD(L_HL);
    L_EXDEHL();
    L_SETDE(SND_STREAM_HDR);
    L_SETBC(0x0003);
    L_LDIR(C2_stream_step + 0x1A);
    L_STEP(57, 8);
    L_EXDEHL();
    hl_index(z, SND_POS, SND_ENTRY);
    z->a = L_RD(L_HL);
    L_EXDEHL();
    L_CALL(l_rst10_add_a, C2_stream_step + 0x28);
    L_STEP(37, 4);
    L_WR16(SND_NOTE_PTR, L_HL);
    z->a = z80_inc8(L_RD(L_HL), &z->f);
    if (L_ZF) {
        L_TAIL(l_voice_off);
        return;
    }
    L_STEP(55, 6);
    L_SETDE(C2_note_freq);
    L_SETHL(L_RD16(SND_NOTE_PTR));
    z->a = z80_and8(L_RD(L_HL), 0x0F, &z->f);
    L_EXDEHL();
    L_CALL(l_rst08_add_2a, C2_stream_step + 0x3B);
    L_STEP(61, 11);
    z->c = L_RD(L_HL);
    L_SETHL(L_HL + 1);
    z->b = L_RD(L_HL);
    L_EXDEHL();
    z->a = L_RD(L_HL);
    rrca4(z);
    z->a = z80_and8(z->a, 0x0F, &z->f);
    if (L_ZF) {
        L_EX(5);
    } else {
        for (;;) {      /* ss_shift */
            L_STEP(27, 6);
            z->b = z80_srl(z->b, &z->f);
            z->c = z80_rr(z->c, &z->f);
            z->a = z80_dec8(z->a, &z->f);
            if (L_ZF)
                break;
            L_EX(5);
        }
    }
    L_STEP(24, 3);      /* ss_freq_voice */
    test_var(z, SND_VOICE);
    L_SETHL(voice_sel(z, SND_V0_FREQ, SND_V1_FREQ, SND_V2_FREQ));
    L_STEP(116, 20);    /* ss_freq_store */
    L_WR(L_HL, z->c);
    z->a = L_RD(L_HL);
    rrca4(z);
    L_SETHL(L_HL + 1);
    L_WR(L_HL, z->a);
    L_SETHL(L_HL + 1);
    L_WR(L_HL, z->b);
    z->a = L_RD(L_HL);
    rrca4(z);
    L_SETHL(L_HL + 1);
    L_WR(L_HL, z->a);
    test_var(z, SND_VOICE);
    L_SETDE(voice_sel(z, SND_V0_VOL, SND_V1_VOL, SND_V2_VOL));
    L_STEP(37, 4);      /* ss_vol_ptr */
    L_SETHL(L_RD16(SND_NOTE_PTR));
    z->a = z80_sub8(L_RD(L_HL), 0x0C, &z->f);
    if (L_ZF) {
        L_EX(5);
        goto ss_silent;
    }
    L_STEP(24, 3);
    test_var(z, SND_STREAM_HDR);
    if (L_ZF) {
        L_EX(5);
        goto ss_hold;
    }
    L_STEP(11, 2);
    z->a = z80_dec8(z->a, &z->f);
    if (L_ZF) {
        L_EX(5);
        L_STEP(52, 7);  /* ss_rise */
        hl_index(z, SND_TICK, SND_ENTRY);
        z->a = L_RD(L_HL);
        z80_cp8(z->a, 0x06, &z->f);
        if (!L_CF) {
            L_EX(5);
            goto ss_hold;
        }
        L_STEP(16, 2);
        z->a = z80_add8(z->a, z->a, &z->f);
        goto ss_vol_store;
    }
    L_STEP(52, 7);
    hl_index(z, SND_TICK, SND_ENTRY);
    z->a = L_RD(L_HL);
    z80_cp8(z->a, 0x06, &z->f);
    if (!L_CF) {
        L_EX(5);
        goto ss_hold;
    }
    L_STEP(16, 2);
    z->a = z80_cpl(z->a, &z->f);
    goto ss_vol_store;
ss_hold:
    L_STEP(24, 3);
    test_var(z, SND_STREAM_HDR + 1);
    if (L_ZF) {
        L_EX(5);
        goto ss_full;
    }
    L_STEP(53, 8);
    z->b = z->a;
    hl_index(z, SND_TICK, SND_ENTRY);
    z->a = z80_sub8(L_RD(L_HL), z->b, &z->f);
    if (L_CF) {
        L_EX(5);
        goto ss_full;
    }
    L_STEP(14, 2);
    z->a = z80_sub8(z->a, 0x0A, &z->f);
    if (!L_CF) {
        L_EX(5);
        goto ss_silent;
    }
    L_STEP(20, 3);
    z->a = z80_neg(z->a, &z->f);
    goto ss_vol_store;
ss_silent:
    L_STEP(16, 2);
    z->a = z80_xor8(z->a, z->a, &z->f);
    goto ss_vol_store;
ss_full:
    L_STEP(7, 1);
    z->a = 0x0A;
ss_vol_store:
    L_STEP(92, 10);
    L_WR(L_DE, z->a);
    hl_index(z, SND_WAVEFORM, SND_VOICE);
    z->a = L_RD(SND_STREAM_HDR + 2);
    L_WR(L_HL, z->a);
    L_SETHL(C2_sound_tempo);
    z->a = L_RD(SND_INDEX);
    L_CALL(l_rst10_add_a, C2_ss_vol_store + 0x14);
    L_STEP(60, 7);
    z->a = L_RD(L_HL);
    L_SETHL(L_RD16(SND_NOTE_PTR) + 1);
    z->e = L_RD(L_HL);
    z->d = 0x00;
    L_SETHL(0x0000);
    z->b = 0x08;
    for (;;) {          /* ss_mul */
        L_STEP(15, 3);
        z->a = z80_srl(z->a, &z->f);
        if (!L_CF) {
            L_EX(5);
        } else {
            L_STEP(11, 1);
            L_SETHL(z80_add16(L_HL, L_DE, &z->f));
        }
        L_STEP(24, 5);  /* ss_mul_next */
        z->e = z80_sla(z->e, &z->f);
        z->d = z80_rl(z->d, &z->f);
        if (--z->b == 0)
            break;
        L_EX(5);
    }
    L_STEP(51, 8);
    z->b = z->l;
    hl_index(z, SND_TICK, SND_ENTRY);
    z->a = z->b;
    z80_cp8(z->a, L_RD(L_HL), &z->f);
    if (!L_ZF) {
        L_EX(6);
        L_RET(C2_ss_mul_next + 0x11);
        return;
    }
    L_STEP(104, 12);
    hl_index(z, SND_POS, SND_ENTRY);
    inc_m(z, L_HL);
    inc_m(z, L_HL);
    hl_index(z, SND_TICK, SND_ENTRY);
    L_WR(L_HL, 0x00);
    L_RET(C2_ss_mul_next + 0x26);
}

/* Shared parts of sound_play_a..d */

/* ld hl,#SND_INDEX; ld a,(hl); add a,a; add a,(hl); ld hl,#sound_table; rst 0x10 */
static void play_entry(Z80 *z, uint16_t ret)
{
    L_SETHL(SND_INDEX);
    z->a = L_RD(L_HL);
    z->a = z80_add8(z->a, z->a, &z->f);
    z->a = z80_add8(z->a, L_RD(L_HL), &z->f);
    L_SETHL(C2_sound_table);
    L_CALL(l_rst10_add_a, ret);
}

/* Entry copy (ldir at `ldir`), stream count for sound 0x0E; ends at *_start */
static void play_hdr(Z80 *z, uint16_t ldir)
{
    L_STEP(20, 2);
    L_SETDE(SND_ENTRY);
    L_SETBC(0x0003);
    L_LDIR(ldir);
    L_STEP(27, 3);
    z->a = L_RD(SND_INDEX);
    z80_cp8(z->a, 0x0E, &z->f);
    if (!L_ZF) {
        L_EX(5);
        return;
    }
    L_STEP(24, 3);
    test_var(z, SND_POS + 0x1C);
    if (L_ZF) {
        L_EX(5);
        L_STEP(7, 1);
        z->a = 0x01;
    } else {
        L_STEP(11, 2);
        z->a = z80_dec8(z->a, &z->f);
        if (L_ZF) {
            L_EX(5);
        } else {
            L_STEP(24, 3);
            test_var(z, SND_POS + 0x1D);
            if (!L_ZF) {
                L_EX(5);
                return;
            }
        }
        L_STEP(19, 2);
        z->a = 0x02;
    }
    L_STEP(13, 1);
    L_WR(SND_NSTREAMS, z->a);
}

/* ld hl,#SND_NSTREAMS; ld b,(hl); ld c,b; clear SND_POS and SND_TICK of the
 * streams (rst 0x18 returns at r1, r2); the first block is charged by the caller */
static void play_clear(Z80 *z, uint16_t r1, uint16_t r2)
{
    L_SETHL(SND_NSTREAMS);
    z->b = L_RD(L_HL);
    z->c = z->b;
    hl_index(z, SND_POS, SND_ENTRY);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_CALL(l_rst18_fill, r1);
    L_STEP(50, 7);
    z->b = z->c;
    hl_index(z, SND_TICK, SND_ENTRY);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_CALL(l_rst18_fill, r2);
}

/* *_start of play_a / play_d: start the sound unless SND_ACTIVE; ends at *_loop */
static void play_start(Z80 *z, uint16_t start)
{
    L_STEP(49, 7);
    hl_index(z, SND_ACTIVE, SND_INDEX);
    test_var(z, L_HL);
    if (!L_ZF) {
        L_EX(5);
        return;
    }
    L_STEP(78, 10);
    inc_m(z, L_HL);
    play_clear(z, start + 0x1C, start + 0x27);
}

/* *_loop: stream_step per stream */
static void play_loop(Z80 *z, uint16_t loop)
{
    for (;;) {
        L_STEP(17, 1);
        L_CALL(l_stream_step, loop + 3);
        L_STEP(28, 3);
        L_SETHL(SND_NSTREAMS);
        dec_m(z, L_HL);
        if (L_ZF) {
            L_EX(5);
            return;
        }
        L_STEP(54, 5);
        L_SETHL(SND_ENTRY);
        inc_m(z, L_HL);
        L_SETHL(SND_VOICE);
        inc_m(z, L_HL);
    }
}

/* *_done up to the clear of SND_ACTIVE; 1 when returned (ret z) */
static int play_done(Z80 *z, uint16_t done)
{
    L_STEP(22, 3);
    test_var(z, SND_STREAM_END);
    if (L_ZF) {
        L_EX(6);
        L_RET(done + 4);
        return 1;
    }
    return 0;
}

/* xor a; ld (SND_STREAM_END),a; SND_ACTIVE of the sound = 0 (cycles by caller) */
static void play_end(Z80 *z)
{
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_WR(SND_STREAM_END, z->a);
    hl_index(z, SND_ACTIVE, SND_INDEX);
    L_WR(L_HL, 0x00);
}

/* sound_play_a: continuous sound (restarts while the trigger stays set) */
void l_sound_play_a(Z80 *z)
{
    L_STEP(49, 6);
    play_entry(z, C2_sound_play_a + 0x0A);
    play_hdr(z, C2_sound_play_a + 0x10);
    play_start(z, C2_play_a_start);
    play_loop(z, C2_play_a_loop);
    if (play_done(z, C2_play_a_done))
        return;
    L_STEP(68, 8);
    play_end(z);
    L_RET(C2_play_a_done + 0x13);
}

/* play_c_loop and play_c_done (sound_play_b continues there) */
static void play_c_tail(Z80 *z)
{
    play_loop(z, C2_play_c_loop);
    if (play_done(z, C2_play_c_done))
        return;
    L_STEP(68, 8);
    play_end(z);
    L_RET(C2_play_c_done + 0x13);
}

/* sound_play_b: start a sound (SND_ACTIVE + 1) */
void l_sound_play_b(Z80 *z)
{
    L_STEP(91, 11);
    hl_index(z, SND_ACTIVE, SND_INDEX);
    inc_m(z, L_HL);
    play_entry(z, C2_sound_play_b + 0x13);
    play_hdr(z, C2_sound_play_b + 0x19);
    L_STEP(67, 9);
    play_clear(z, C2_play_b_start + 0x0F, C2_play_b_start + 0x1A);
    L_STEP(12, 1);
    play_c_tail(z);
}

/* sound_play_c: continue a sound */
void l_sound_play_c(Z80 *z)
{
    L_STEP(49, 6);
    play_entry(z, C2_sound_play_c + 0x0A);
    play_hdr(z, C2_sound_play_c + 0x10);
    play_c_tail(z);
}

/* sound_play_d: one-shot sound; at its end the trigger is cleared or, per
 * sound, repeated / chained */
void l_sound_play_d(Z80 *z)
{
    L_STEP(49, 6);
    play_entry(z, C2_sound_play_d + 0x0A);
    play_hdr(z, C2_sound_play_d + 0x10);
    play_start(z, C2_play_d_start);
    play_loop(z, C2_play_d_loop);
    if (play_done(z, C2_play_d_done))
        return;
    L_STEP(116, 14);
    play_end(z);
    hl_index(z, SND_TRIG, SND_INDEX);
    z->a = L_RD(SND_INDEX);
    z80_cp8(z->a, 0x08, &z->f);
    if (L_ZF) {         /* coin_repeat */
        L_EX(5);
        L_STEP(21, 2);
        dec_m(z, L_HL);
        L_RET(C2_coin_repeat + 1);
        return;
    }
    L_STEP(14, 2);
    z80_cp8(z->a, 0x0C, &z->f);
    if (L_ZF) {         /* top_score_end */
        L_EX(5);
        L_STEP(18, 2);
        dec_m(z, L_HL);
        if (L_ZF) {
            L_EX(5);
        } else {
            L_STEP(17, 3);
            /* bit 0,(hl): bits 5 / 3 from WZ high byte (jr z,top_score_end) */
            z80_bit_mem(0, L_RD(L_HL), (uint8_t)(C2_top_score_end >> 8), &z->f);
            if (L_ZF) {
                L_EX(6);
                L_RET(C2_top_score_end + 5);
                return;
            }
        }
        L_STEP(30, 3);  /* top_score_part2 */
        z->a = 0x01;
        L_WR(SND_TOP_SCORE_2, z->a);
        L_RET(C2_top_score_part2 + 5);
        return;
    }
    L_STEP(14, 2);
    z80_cp8(z->a, 0x14, &z->f);
    if (L_ZF) {         /* perfect_end */
        L_EX(5);
        L_STEP(40, 4);
        L_WR(L_HL, 0x00);
        L_SETHL(SND_DIVE);
        L_WR(L_HL, 0x01);
        L_RET(C2_perfect_end + 7);
        return;
    }
#if GALAGA_REVB
    L_STEP(14, 2);
    z80_cp8(z->a, 0x07, &z->f);
    if (L_ZF) {         /* captive_kill_end: clear triggers and SND_ACTIVE except 0x08 / 0x0B */
        L_EX(5);
        L_STEP(42, 5);
        L_WR(L_HL, 0x00);
        L_SETHL(SND_TRIG);
        z->a = z80_xor8(z->a, z->a, &z->f);
        z->b = 0x08;
        L_CALL(l_rst18_fill, C2_captive_kill_end + 0x09);
        L_STEP(43, 6);
        L_SETHL(L_HL + 1);
        L_WR(L_HL, z->a);
        L_SETHL(L_HL + 2);
        z->b = 0x0C;
        L_CALL(l_rst18_fill, C2_captive_kill_end + 0x10);
        L_STEP(28, 3);
        L_SETHL(SND_ACTIVE);
        z->b = 0x08;
        L_CALL(l_rst18_fill, C2_captive_kill_end + 0x16);
        L_STEP(43, 6);
        L_SETHL(L_HL + 1);
        L_WR(L_HL, z->a);
        L_SETHL(L_HL + 2);
        z->b = 0x0C;
        L_CALL(l_rst18_fill, C2_captive_kill_end + 0x1D);
        L_STEP(10, 1);
        L_RET(C2_captive_kill_end + 0x1D);
        return;
    }
#endif
    L_STEP(20, 2);
    L_WR(L_HL, 0x00);
    L_RET(C2_coin_repeat - 1);
}

/* sound_update checks */

/* ld hl,#SND_INDEX; ld (hl),#idx (cycles by caller) */
static inline void set_index(Z80 *z, uint8_t idx)
{
    L_SETHL(SND_INDEX);
    L_WR(L_HL, idx);
}

/* chk_<x> / cont_<x>: trigger starts (play_b), else SND_ACTIVE continues (play_c) */
static void chk_bc(Z80 *z, uint8_t idx, uint16_t trig, uint16_t chk, uint16_t cont)
{
    L_STEP(44, 5);
    set_index(z, idx);
    test_var(z, trig);
    if (L_ZF) {
        L_EX(5);
        L_STEP(24, 3);
        test_var(z, SND_ACTIVE + idx);
        if (L_ZF) {
            L_EX(5);
            return;
        }
        L_STEP(17, 1);
        L_CALL(l_sound_play_c, cont + 0x09);
        return;
    }
    L_STEP(34, 3);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_WR(trig, z->a);
    L_CALL(l_sound_play_b, chk + 0x12);
    L_STEP(12, 1);
}

/* trigger set: sound_play_d; 1 when called */
static int chk_d(Z80 *z, uint8_t idx, uint16_t trig, uint16_t chk)
{
    L_STEP(24, 3);
    test_var(z, trig);
    if (L_ZF) {
        L_EX(5);
        return 0;
    }
    L_STEP(37, 3);
    set_index(z, idx);
    L_CALL(l_sound_play_d, chk + 0x0E);
    return 1;
}

/* trigger set: sound_play_a, else SND_ACTIVE = 0; 1 when called (the caller
 * charges the following jr or block) */
static int chk_a(Z80 *z, uint8_t idx, uint16_t trig, uint16_t chk)
{
    L_STEP(24, 3);
    test_var(z, trig);
    if (L_ZF) {
        L_EX(5);
        L_STEP(13, 1);
        L_WR(SND_ACTIVE + idx, z->a);
        return 0;
    }
    L_STEP(37, 3);
    set_index(z, idx);
    L_CALL(l_sound_play_a, chk + 0x0E);
    return 1;
}

/* NMI body: triggers to sounds, WSG register copy */
void l_sound_update(Z80 *z)
{
    L_STEP(27, 3);
    test_var(z, SND_RESET);
    if (!L_ZF) {
        L_TAIL(l_sound_reset);
        return;
    }
    L_STEP(40, 4);
    L_SETHL(SND_WSG_REGS);
    L_WR(L_HL, 0x00);
    L_SETDE(SND_V0_FREQ);
    L_SETBC(0x000F);
    L_LDIR(C2_sound_update + 18);
    L_STEP(27, 3);
    test_var(z, SND_MUTE);
    if (!L_ZF) {        /* upd_mute */
        L_STEP(40, 4);
        L_SETHL(SND_TRIG);
        L_WR(L_HL, 0x00);
        L_SETDE(SND_BOSS_KILL);
        L_SETBC(0x0015);
        L_LDIR(C2_upd_mute + 11);
        L_STEP(40, 4);
        L_SETHL(SND_ACTIVE);
        L_WR(L_HL, 0x00);
        L_SETDE(SND_ACTIVE + 1);
        L_SETBC(0x0016);
        L_LDIR(C2_upd_mute + 24);
        goto wsg_out;
    }
    L_STEP(24, 3);
    test_var(z, SND_COIN_ADD);
    if (L_ZF) {
        L_EX(5);
    } else {
        L_STEP(41, 5);
        L_SETHL(SND_COIN);
        z->a = z80_add8(z->a, L_RD(L_HL), &z->f);
        L_WR(L_HL, z->a);
        z->a = z80_xor8(z->a, z->a, &z->f);
        L_WR(SND_COIN_ADD, z->a);
    }
    L_STEP(24, 3);      /* upd_sweep */
    test_var(z, SND_BREATHE);
    if (L_ZF) {
        L_EX(5);
        goto chk_dive;
    }
    L_STEP(37, 4);
    z->a = L_RD(BREATHE_DIR);
    L_SETHL(SND_SWEEP_SEL);
    z80_cp8(z->a, L_RD(L_HL), &z->f);
    if (L_ZF) {         /* sweep_tick */
        L_EX(5);
        L_STEP(42, 5);
        L_SETHL(SND_TICK);
        inc_m(z, L_HL);
        z->a = L_RD(L_HL);
        z80_cp8(z->a, 0x22, &z->f);
        if (!L_ZF) {
            L_EX(5);
            goto sweep_apply;
        }
        L_STEP(40, 4);
        L_WR(L_HL, 0x00);
        z->a = z80_inc8(L_RD(SND_SWEEP_STEP), &z->f);
        L_WR(SND_SWEEP_STEP, z->a);
    } else {
        L_STEP(24, 3);
        L_WR(SND_SWEEP_SEL, z->a);
        z->a = z80_inc8(z->a, &z->f);
        if (L_ZF) {     /* sweep_set_b */
            L_EX(5);
            L_STEP(39, 3);
            L_SETHL(C2_sweep_b);
            L_WR16(SND_SWEEP_PTR, L_HL);
            L_WR(SND_TICK, z->a);
        } else {
            L_STEP(55, 5);
            L_SETHL(C2_sweep_a);
            L_WR16(SND_SWEEP_PTR, L_HL);
            z->a = z80_xor8(z->a, z->a, &z->f);
            L_WR(SND_TICK, z->a);
        }
        L_STEP(25, 2);  /* sweep_set_step */
        L_WR(SND_SWEEP_STEP, z->a);
    }
    L_STEP(27, 2);      /* sweep_load */
    L_SETHL(L_RD16(SND_SWEEP_PTR));
    L_CALL(l_rst08_add_2a, C2_sweep_load + 4);
    L_STEP(58, 7);
    z->e = L_RD(L_HL);
    L_SETHL(L_HL + 1);
    z->d = L_RD(L_HL);
    L_WR16(SND_SWEEP_DELTA, L_DE);
    z->a = 0x1F;
    L_CALL(l_rst10_add_a, C2_sweep_load + 14);
    L_STEP(40, 5);
    z->e = L_RD(L_HL);
    L_SETHL(L_HL + 1);
    z->d = L_RD(L_HL);
    L_WR16(SND_SWEEP_FREQ, L_DE);
sweep_apply:
    L_STEP(146, 16);
    L_SETHL(L_RD16(SND_SWEEP_FREQ));
    L_SETDE(L_RD16(SND_SWEEP_DELTA));
    L_SETHL(z80_add16(L_HL, L_DE, &z->f));
    L_WR16(SND_SWEEP_FREQ, L_HL);
    z->a = z->h;
    L_WR(SND_V0_FREQ, z->a);
    rrca4(z);
    L_WR(SND_V0_FREQ + 1, z->a);
    z->a = 0x0A;
    L_WR(SND_V0_VOL, z->a);
    z->a = z80_xor8(z->a, z->a, &z->f);
    L_WR(SND_WAVEFORM, z->a);
chk_dive:
    chk_bc(z, 0x13, SND_DIVE, C2_chk_dive, C2_cont_dive);
    chk_bc(z, 0x0F, SND_SHOT, C2_chk_shot, C2_cont_shot);
    chk_bc(z, 0x03, SND_BEE_KILL, C2_chk_bee_kill, C2_cont_bee_kill);
    chk_bc(z, 0x02, SND_BUTTERFLY_KILL, C2_chk_butterfly_kill, C2_cont_butterfly_kill);
    chk_bc(z, 0x04, SND_BOSS_HIT, C2_chk_boss_hit, C2_cont_boss_hit);
    chk_bc(z, 0x01, SND_BOSS_KILL, C2_chk_boss_kill, C2_cont_boss_kill);
    chk_d(z, 0x12, SND_TRANSFORM, C2_chk_transform);
    /* chk_beam */
    L_STEP(24, 3);
    test_var(z, SND_BEAM);
    if (L_ZF) {         /* beam_off */
        L_EX(5);
        L_STEP(13, 1);
        L_WR(SND_ACTIVE + 0x05, z->a);
    } else {
        L_STEP(37, 3);
        set_index(z, 0x05);
        L_CALL(l_sound_play_a, C2_chk_beam + 0x0E);
        L_STEP(48, 5);
        L_SETHL(SND_BEAM_DIV);
        inc_m(z, L_HL);
        z->a = L_RD(SND_BEAM_DIV);
        z80_cp8(z->a, 0x06, &z->f);
        if (L_CF) {
            L_EX(5);
        } else {
            L_STEP(37, 4);
            L_WR(L_HL, 0x00);
            z->a = L_RD(SND_BEAM_VOL);
            z80_cp8(z->a, 0x04, &z->f);
            if (L_CF) { /* beam_vol_wrap */
                L_EX(5);
                L_STEP(7, 1);
                z->a = 0x0C;
            } else {
                L_STEP(16, 2);
                z->a = z80_dec8(z->a, &z->f);
            }
            L_STEP(13, 1);      /* beam_vol_set */
            L_WR(SND_BEAM_VOL, z->a);
        }
        L_STEP(38, 3);  /* beam_vol_out */
        z->a = L_RD(SND_BEAM_VOL);
        L_WR(SND_V2_VOL, z->a);
    }
    /* chk_beam_pull */
    L_STEP(24, 3);
    test_var(z, SND_BEAM_PULL);
    if (L_ZF) {         /* beam_pull_off */
        L_EX(5);
        L_STEP(13, 1);
        L_WR(SND_ACTIVE + 0x06, z->a);
    } else {
        L_STEP(37, 3);
        set_index(z, 0x06);
        L_CALL(l_sound_play_a, C2_chk_beam_pull + 0x0E);
        L_STEP(42, 5);
        L_SETHL(SND_PULL_DIV);
        inc_m(z, L_HL);
        z->a = L_RD(L_HL);
        z80_cp8(z->a, 0x1C, &z->f);
        if (!L_ZF) {
            L_EX(5);
        } else {
            L_STEP(47, 5);
            z->a = z80_xor8(z->a, z->a, &z->f);
            L_WR(SND_PULL_DIV, z->a);
            z->a = z80_inc8(L_RD(SND_PULL_WAVE), &z->f);
            L_WR(SND_PULL_WAVE, z->a);
        }
        L_STEP(38, 3);  /* pull_wave_out */
        z->a = L_RD(SND_PULL_WAVE);
#if GALAGA_REVB
        L_WR(SND_WAVEFORM, z->a);
#else
        L_WR(SND_WAVEFORM + 2, z->a);
#endif
    }
    if (chk_a(z, 0x09, SND_CAPTURED, C2_chk_captured))
        L_STEP(12, 1);
    /* chk_captive_kill */
#if GALAGA_REVB
    if (chk_d(z, 0x07, SND_CAPTIVE_KILL, C2_chk_captive_kill)) {
        L_STEP(10, 1);
        goto chk_coin;
    }
#else
    chk_d(z, 0x07, SND_CAPTIVE_KILL, C2_chk_captive_kill);
#endif
    if (chk_a(z, 0x11, SND_RESCUE, C2_chk_rescue))
        L_STEP(12, 1);
    chk_d(z, 0x0D, SND_CHAL_START, C2_chk_chal_start);
    /* chk_chal_result */
#if GALAGA_REVB
    if (chk_d(z, 0x0E, SND_CHAL_RESULT, C2_chk_chal_result)) {
        L_STEP(40, 4);
#else
    chk_d(z, 0x0E, SND_CHAL_RESULT, C2_chk_chal_result);
    L_STEP(24, 3);      /* chal_result_vol */
    test_var(z, SND_CHAL_RESULT);
    if (L_ZF) {
        L_EX(5);
    } else {
        L_STEP(40, 4);
#endif
        z->a = 0x09;
        L_WR(SND_V1_VOL, z->a);
        z->a = 0x06;
        L_WR(SND_V2_VOL, z->a);
    }
    chk_d(z, 0x14, SND_CHAL_PERFECT, C2_chk_chal_perfect);
    chk_d(z, 0x15, SND_BADGE, C2_chk_badge);
    chk_d(z, 0x0A, SND_EXTRA_SHIP, C2_chk_extra_ship);
    chk_d(z, 0x0B, SND_GAME_START, C2_chk_game_start);
    if (chk_a(z, 0x10, SND_HISCORE, C2_chk_hiscore))
        L_STEP(12, 1);
    chk_d(z, 0x0C, SND_TOP_SCORE, C2_chk_top_score);
    chk_d(z, 0x16, SND_TOP_SCORE_2, C2_chk_top_score_2);
#if GALAGA_REVB
chk_coin:
#endif
    chk_d(z, 0x08, SND_COIN, C2_chk_coin);
    L_STEP(12, 1);      /* upd_done */
wsg_out:
    L_STEP(30, 3);
    L_SETHL(SND_WSG_REGS);
    L_SETDE(WSG_FREQ0);
    L_SETBC(0x0010);
    L_LDIR(C2_wsg_out + 9);
    L_STEP(88, 7);
    z->a = L_RD(SND_WAVEFORM);
    L_WR(WSG_WAVE0, z->a);
    z->a = L_RD(SND_WAVEFORM + 1);
    L_WR(WSG_WAVE1, z->a);
    z->a = L_RD(SND_WAVEFORM + 2);
    L_WR(WSG_WAVE2, z->a);
    L_RET(C2_wsg_out + 0x1D);
}

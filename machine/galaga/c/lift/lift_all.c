/* Lifted routines (SPEC-cport.md 4.12): one translation unit with every
 * c/lift/<cpu>/<module>.c and the registry (lift.h). Compiled per set with
 * -I build/<set>/c/gen for the ROM label headers (cgen.py, C44). */
#include "lift.h"
#include "galaga_machine.h"
#include "cpu2_labels.h"

void l_rst08_add_2a(Z80 *z);
void l_rst10_add_a(Z80 *z);
void l_rst18_fill(Z80 *z);
void l_sound_update(Z80 *z);
void l_sound_play_b(Z80 *z);
void l_stream_step(Z80 *z);
void l_sound_reset(Z80 *z);
void l_voice_off(Z80 *z);
void l_idle(Z80 *z);

#include "cpu2/gg1_7_init.c"
#include "cpu2/gg1_7_sound.c"

#define L_ENTRY(cpu, label, fn) { cpu, C##cpu##_##label, fn, #label, 0 }
#define L_ENTRY_NORET(cpu, label, fn) { cpu, C##cpu##_##label, fn, #label, 1 }   /* C52 */

const LiftEntry galaga_lift[] = {
    L_ENTRY(2, rst08_add_2a, l_rst08_add_2a),
    L_ENTRY(2, rst10_add_a, l_rst10_add_a),
    L_ENTRY(2, rst18_fill, l_rst18_fill),
    L_ENTRY(2, sound_update, l_sound_update),
    L_ENTRY(2, sound_play_a, l_sound_play_a),
    L_ENTRY(2, sound_play_b, l_sound_play_b),
    L_ENTRY(2, sound_play_c, l_sound_play_c),
    L_ENTRY(2, sound_play_d, l_sound_play_d),
    L_ENTRY(2, stream_step, l_stream_step),
    L_ENTRY(2, sound_reset, l_sound_reset),
    L_ENTRY(2, voice_off, l_voice_off),
    L_ENTRY(2, NMI, l_NMI),
    L_ENTRY_NORET(2, RESET, l_RESET),
    L_ENTRY_NORET(2, cpu2_init, l_cpu2_init),
    L_ENTRY_NORET(2, init_wait_start, l_init_wait_start),
    L_ENTRY_NORET(2, init_sum_loop, l_init_sum_loop),
    L_ENTRY_NORET(2, init_wait_ack, l_init_wait_ack),
    L_ENTRY_NORET(2, idle, l_idle),
};
const unsigned galaga_nlift = sizeof galaga_lift / sizeof galaga_lift[0];

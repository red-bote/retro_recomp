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

#include "cpu2/gg1_7_init.c"
#include "cpu2/gg1_7_sound.c"

#define L_ENTRY(cpu, label, fn) { cpu, C##cpu##_##label, fn, #label }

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
};
const unsigned galaga_nlift = sizeof galaga_lift / sizeof galaga_lift[0];

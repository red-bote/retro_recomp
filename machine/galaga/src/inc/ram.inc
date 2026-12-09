;;=============================================================================
;; ram.inc: Galaga shared work RAM variables (SPEC.md 6a, D28, D31).
;; Only addresses with a role verified in code analysis are named.
;; RAM1 0x8800-0x8BFF, RAM2 0x9000-0x93FF, RAM3 0x9800-0x9BFF (hw.inc).
;;=============================================================================

;; Per-slot arrays, index = sprite slot (even offset 0x00-0x7E)
OBJ_STATE       = 0x8800        ; object state byte (spawn sets 1)
SPR_CODE_BUF    = 0x8B00        ; +0 sprite code, +1 color set; copied to SPRITE_CODE
SPR_POSN_BUF    = 0x9300        ; +0 y, +1 x; copied to SPRITE_POSN
SPR_CTRL_BUF    = 0x9B00        ; +0 flip/size flags, +1 x msb; copied to SPRITE_CTRL

;; Fixed slots (offsets into the per-slot arrays)
SLOT_FIGHTER    = 0x62          ; player fighter
SLOT_FIGHTER2   = 0x60          ; second fighter of the dual fighter (rescue t29_copy_pos; kept at FIGHTER_POSN + 0x0F)
SLOT_SHOT1      = 0x64          ; player shots
SLOT_SHOT2      = 0x66
SLOT_ESHOT0     = 0x68          ; enemy shots 0x68-0x76
;; Formation slot groups (normal stages; set_slot_codes, trace slot_types stage 1; challenging stages use
;; chal_enemy_codes for the same slots)
SLOT_BEE        = 0x08          ; bees 0x08-0x2E (20), code SPR_BEE_0 | CS_SPR_BEE
SLOT_BOSS       = 0x30          ; bosses 0x30-0x36 (4), code SPR_BOSS_0
SLOT_AUX        = 0x38          ; 0x38-0x3E: wave_entry extra enemies, transform copies (mcmd_f2_spawn); no formation
SLOT_BUTTERFLY  = 0x40          ; butterflies 0x40-0x5E (16), code SPR_BUTTERFLY_0 | CS_SPR_BUTTERFLY

;; Screen positions in tile RAM (SPEC.md D43): x/y screen cells (hw.inc TILE_PF). Digit fields are
;; written leftward: +n = 10^n digit. Text anchors are the rightmost character.
TILE_P1_SCORE   = 0x83F8        ; x 5 y 1: player 1 score ones digit (init_scores, hs_entry +5); digits 0x83F8 (units)
                                ; .. 0x83FD (hundred-thousands), +1 address per decimal place (trace residues, extra_ship)
TILE_P2_SCORE   = 0x83E3        ; x 26 y 1: player 2 score ones digit
TILE_HI_SCORE   = 0x83ED        ; x 16 y 1: high score ones digit (draw_score_header; update_score +5)
TILE_1UP        = 0x83D9        ; x 4 y 0: 1UP text (draw_player_up, blink dpu_copy)
TILE_2UP        = 0x83C4        ; x 25 y 0: 2UP text
TILE_LIVES      = 0x801D        ; x 0 y 34: reserve ships (draw_lives)
TILE_BADGES     = 0x8002        ; x 27 y 34: stage badges, rows 34-35 (draw_stage_badges, put_badge)
TILE_CREDIT     = 0x803C        ; x 1 y 35: credit display (coin_credit_task)

FIGHTER_POSN    = 0x9362        ; fighter position byte moved by the controls (move_fighter)

;; Task schedulers (IRQ): nonzero byte n enables task n
TASK_EN_CPU0    = 0x9000        ; 32 tasks, table task_table (CPU0 0x0096)
TASK_EN_CPU1    = 0x9020        ; 8 tasks, table task_table (CPU1 0x003B)

;; Motion objects (CPU1 interpreter 0x0902), 12 records of MOT_REC_SIZE bytes (SPEC.md D52); fields reached as
;; (ix+MR_*) / (iy+MR_*) (hint irec). Roles from code; trace mot_rec (ramdump play, frames 900-5454) noted per field.
MOT_RECS        = 0x9100
MOT_REC_SIZE    = 0x14
MR_V_FRAC       = 0x00          ; vertical position low byte (bit 7 = half step); sprite = 2 * MR_V + bit 7
MR_V            = 0x01          ; vertical position (trace: matches SPRITE_POSN +1 by the mv_to_sprite formula, 99%)
MR_H_FRAC       = 0x02          ; horizontal position low byte (bit 7 = half step)
MR_H            = 0x03          ; horizontal position (trace: SPR_POSN_BUF +0 = 2 * MR_H + bit 7 [+ MR_FORM_DH], 96%;
                                ; the rest +-1 while homing)
MR_HEADING_LO   = 0x04          ; heading low byte; MR_HEADING_DELTA added each frame, carry into MR_HEADING
MR_HEADING      = 0x05          ; heading high byte (trace: 16-bit heading += MR_HEADING_DELTA per frame, 4590/4590)
MR_TARGET_V     = 0x06          ; target vertical: mcmd_fc_until_y, home position (mcmd_fb_formation)
MR_TARGET_H     = 0x07          ; target horizontal (home position) (trace: homing ends within 1 of target, 31/32)
MR_SCRIPT       = 0x08          ; word: CPU1 motion script pointer
MR_SPEED_ODD    = 0x0A          ; speed on odd frames (step byte 0 low nibble)
MR_SPEED_EVEN   = 0x0B          ; speed on even frames (step byte 0 high nibble)
MR_HEADING_DELTA = 0x0C         ; step byte 1, negated when MR_FLAGS bit 7
MR_DURATION     = 0x0D          ; step duration counter
MR_FIRE_CNT     = 0x0E          ; fire countdown (reload WAVE_FIRE_INTERVAL)
MR_FIRE_MASK    = 0x0F          ; fire mask (srl at 0; bit out 1 = fire attempt)
MR_SLOT         = 0x10          ; sprite slot
MR_FORM_DH      = 0x11          ; formation displacement added to horizontal while homing (FORM_DISP)
MR_FORM_DV      = 0x12          ; formation displacement added to vertical while homing
MR_FLAGS        = 0x13          ; b0 active, b5 run until MR_V = MR_TARGET_V, b6 homing to formation, b7 mirrored
                                ; (trace: only bits 0, 5, 6, 7 seen set)

;; Stream pointers
SPAWN_PTR       = 0x9280        ; next spawn record for spawn_object (spawn_object)
DEMO_PTR        = 0x9282        ; attract demo control stream (0x1700)

;; Sprite RAM copy handshake (copy_sprites_lo CPU1 / copy_sprites_hi CPU0)
SPR_COPY_BUSY0  = 0x92D6        ; CPU0 copying slots 0x40-0x7E
SPR_COPY_BUSY1  = 0x92D7        ; CPU1 copying slots 0x00-0x3E

;; Difficulty
DIFF_PARAMS     = 0x99C0        ; 10 nibbles from a 5-byte diff_rows_tab row (load_diff_params) at 0x99C0-0x99C9;
                                ; +0: diff_tab_c0 index (FIRE_MASK_DIFF)
DIFF_LAUNCH_BOSS = 0x99C1       ; diff_tab_c1 index -> LAUNCH_R_BOSS (difficulty_update)
DIFF_LAUNCH_BUTTERFLY = 0x99C2  ; diff_tab_c2 index -> LAUNCH_R_BUTTERFLY
DIFF_LAUNCH_BEE = 0x99C3        ; diff_tab_c3 index -> LAUNCH_R_BEE
MOT_ACTIVE_MAX  = 0x99C4        ; timer launches held while MOT_ACTIVE >= this; = MOT_ACTIVE_MAX_LATE once
                                ; TIMER_SCREEN < 0x3C (difficulty_update); attract 2 (trace ram99_diff: stage 9 3 -> 4)
MOT_ACTIVE_MAX_LATE = 0x99C5    ; later MOT_ACTIVE_MAX (stage 1: 2, stage 9: 4)
DIFF_BEAM_PERIOD = 0x99C6       ; CURRP_BEAM_STEP_PERIOD at beam start (stage 1: 0x0C, stage 9: 6)
ENEMIES_LOW_MAX = 0x99C7        ; ENEMIES_LOW while ENEMIES_LEFT is below (stage 1: 6, stage 9: 9)
DIFF_FAST_ENTRY = 0x99C8        ; nonzero: motion command F0 takes the fast formation entry (mscr_wave_N_fast,
                                ; speed 0x44 vs 0x23); diff_rows nibble 8: stage >= 8, not challenging stages
DIFF_FAST_REDIVE = 0x99C9       ; nonzero: motion command EF takes the fast repeat dive (mscr_*_fast, speed 0x23
                                ; vs 0x12) at the re-dive point (ENEMIES_LOW phase); diff_rows nibble 9: stage >= 12
                                ; (rank D: also 8-10), not challenging stages (trace mcmd_ef, altered run)

;; Sound (CPU2)
SND_TRIG        = 0x9AA0        ; trigger flags set by CPU0 (sound_trig_tab), read by CPU2
SND_BREATHE     = 0x9AA0        ; SND_TRIG + 0: formation breathing sweep on voice 0 (sweep_a / sweep_b by BREATHE_DIR);
                                ; 1 from sway_stop, 0 at round_check (trace: 1 only while GAMEPLAY_ON = 3; not a stream sound)
SND_INDEX       = 0x9A74        ; current sound (index into sound_table)
SND_ENTRY       = 0x9A75        ; 3-byte sound_table entry copy
SND_NOTE_PTR    = 0x9A7A        ; current note event
SND_SWEEP_PTR   = 0x9A82        ; sweep_a / sweep_b base
SND_TICK        = 0x9A00        ; per sound entry: tick counter (stream_step +1; attack/hold/release time)
SND_WSG_REGS    = 0x9A60        ; copy of WSG 0x6810-0x681F (frequency/volume), written out by the NMI
SND_WAVEFORM    = 0x9A70        ; 3 voices: WSG waveform (stream header +2), written to 0x6805/0x680A/0x680F
SND_STREAM_HDR  = 0x9A88        ; 3-byte stream header copy: +0 attack shape (0 none, 1 volume 2t, 2+ 15-t, for t < 6),
                                ; +1 hold ticks before a 10-tick linear release (0: constant volume 10), +2 WSG waveform 0-7

;; Stack tops (ld sp; SPEC.md D31)
STACK_CPU0      = 0x90A0        ; CPU0 main (0x02D3)
STACK_CPU1      = 0x9100        ; below MOT_RECS
STACK_CPU2      = 0x9B00        ; below SPR_CTRL_BUF
STACK_TEST_TILE = 0x8400        ; self_test stack in tile code RAM while color RAM and work RAM are tested
STACK_TEST_RAM1 = 0x8B00        ; self_test stack in RAM1 while tile RAM is retested, below SPR_CODE_BUF

;; CPU2 reset handshake (cpu2_init); shares the address with MOT_RECS+1 (boot only)
CPU2_ROM_STATUS = 0x9101        ; CPU2 writes 0xFF (ROM sum ok) or 0x11; CPU0 clears

;; Scratch overlays of MOT_RECS outside play (D41 batch 11; trace ram90 with play / test_mode).
;; Same value as MOT_RECS: gen.py keeps MOT_RECS (first defined); sites use addr hints.
ROM_TEST_CHIP   = 0x9102        ; boot (MOT_RECS+2): rom_test chip 1-4, then CPU1 / CPU2 failure value;
                                ; rom_fail prints it as two digits
BK_SCORE_ADD    = 0x9100        ; game over: 4-byte BCD (high byte first) built from a player's screen score
                                ; by add_score_total, added to BK_SCORE
TEST_IN_HIST    = 0x9110        ; service mode, 8 bytes (test_mode_loop): group IO51_BUF at +0, IO51_BUF+1 at +4;
                                ; per group +0 raw (0 = pressed), +1 / +2 previous frames, +3 new presses
                                ; (1 = pressed 2 frames after 2 frames released); +7 low nibble vs input_seq;
                                ; TEST_SEQ_POS reset while +0 bit 0 is 1
SND_RESET       = 0x9AB8        ; nonzero: sound_reset
SND_NMI_BUSY    = 0x9A8C        ; rev. B only: nonzero while the NMI runs sound_update (re-entry guard)

;; Game flow (CPU0)
GAME_MODE       = 0x9201        ; MODE_ATTRACT / MODE_CREDIT / MODE_GAME
MODE_ATTRACT    = 0x01             ; set at boot (0x0333) and when no credits remain
MODE_CREDIT     = 0x02             ; credits present, waiting for start (0x037E, 0x09EF)
MODE_GAME       = 0x03             ; start pressed, credits taken (0x0A14)
ATTRACT_STEP    = 0x9203        ; attract sequencer step 0-14 (task_02, attract_next)
CREDITS         = 0x99B8        ; credit count, BCD
TWO_PLAYERS     = 0x99B3        ; nonzero: 2-player game (set at 0x0A0D)

;; Player blocks (CPU0; RAM map pass D41 batch 10, D42; traces ram98 with play / play2).
;; CURRP_ block 0x9820-0x985F = active player, IDLEP_ block 0x9860-0x989F = idle player (same layout,
;; +0x40). swap_player_state exchanges the blocks at a turn change, and OBJ_STATE / TASK_EN_CPU0 with
;; IDLEP_FORM / IDLEP_TASKEN. CURRP_NUM tells which physical player is active.
CURRP_LIVES             = 0x9820        ; remaining ships (from SHIPS_DIP; lose_life)
CURRP_STAGE             = 0x9821        ; stage number (next_stage increments)
CURRP_WAVE_PTR          = 0x9822        ; entry stream pointer read by wave_entry (task 8)
CURRP_ENTRY_DONE        = 0x9824        ; 0 at stage_init; 1 when the entry stream ended (0x7F) and MOT_ACTIVE is 0
                                        ; (we_end); formation_sway then stops at FORM_DISP 0 and enables TASKEN_BREATHE
CURRP_STAGE_PHASE       = 0x9825        ; (CURRP_STAGE + 1) & 3; 0 = challenging stage
CURRP_WAVE_NUM          = 0x9826        ; incremented at each 0x7E wave break
CURRP_DUAL_FIGHTER      = 0x9827        ; 1 after rescue (t29_release_check / t29_dual); 0 when a fighter of the pair is lost (CPU1 explode_at)
CURRP_BEAM_BOSS_SLOT    = 0x9828        ; slot of the boss using the beam (beam_start)
CURRP_BEAM_MOT_REC      = 0x9829        ; low byte of the beam boss motion record (MOT_RECS + n * MOT_REC_SIZE; CPU1
                                        ; mcmd_f4_aim); CPU0 writes MR_DURATION through it (beam_colors, fighter_captured)
CURRP_BEAM_STEP_PERIOD  = 0x982A        ; BEAM_STEP_TIMER reload: DIFF_BEAM_PERIOD at beam start, 0x0A during pull, 3 on abort
CURRP_BEAM_BUSY         = 0x982B        ; non-zero: no new beam dive. Set at beam dive queue (lq_beam_set); stays set while a
                                        ; captured fighter is held and while CURRP_DUAL_FIGHTER; cleared at beam end without capture
                                        ; (beam_end), t29_release_check (C != 0), kill of the beam boss / code 7 object (CPU1 hit_beam_boss),
                                        ; dual fighter loss (CPU1 fighter_collision); attract sets 1 / 0 (trace beam_dive)
CURRP_BEAM_TURN         = 0x982C        ; group launch counter at lq_boss; beam dive on every second launch
CURRP_XFORM_SLOT        = 0x982D        ; transform: picked formation slot
CURRP_XFORM_COLOR       = 0x982E        ; transform: slot color set (flash alternates with CURRP_XFORM_TYPE)
CURRP_XFORM_TYPE        = 0x982F        ; transform: (CURRP_STAGE >> 2) mod 3 + 4
CURRP_BOSS_KILL_SCORE   = 0x9830        ; 4 bosses x [count of 100 points][0x80 | score sprite] (boss_score_tab)
CURRP_BONUS_AT          = 0x983E        ; next extra ship score / 10000 (trace residues, extra_ship: 0x02 at game start,
                                        ; 0x07 at 20040, default DIP); BONUS_FIRST at game_start; update_score compares
                                        ; the score with it, then adds BONUS_NEXT, a ship and BK_BONUS
CURRP_TIMER_SCREEN      = 0x983F        ; TIMER_SCREEN kept across swap_player_state
CURRP_NUM               = 0x9840        ; 0 = player 1, 1 = player 2 (MSG_PLAYER_1 + CURRP_NUM)
CURRP_XFORM_PHASE       = 0x9841        ; transform: 0xC0 -> 0 flash; 0xE0 hold while fire is off; 0 idle
CURRP_FIGHTER_IN_PLAY   = 0x9842        ; 1 from resume_play / attract_demo2; 0 at stage_init and on FIGHTER_LOST
                                        ; (rc_fighter_lost); wave_entry holds at a 0x7E wave break while 0
CURRP_ENEMIES_SAVED     = 0x9843        ; ENEMIES_LEFT at the end of a life (re_timer); after the swap 0 = next stage,
                                        ; else build_waves + READY. 0x29 = 40 enemies + captured fighter (trace enemies_saved, play2)
CURRP_HITS              = 0x9844        ; 16-bit, results "NUMBER OF HITS" (0x0529)
CURRP_SHOTS_FIRED       = 0x9846        ; 16-bit, incremented by fire_shot; results "SHOTS FIRED" (0x051d)
CURRP_SND_BREATHE       = 0x9848        ; SND_BREATHE kept across swap_player_state
IDLEP_LIVES             = 0x9860        ; idle player's ships; 0xFF = idle player out
IDLEP_XFORM_SLOT        = 0x986D        ; stage_init sets 1 (as CURRP_XFORM_SLOT)
IDLEP_BONUS_AT          = 0x987E        ; BONUS_FIRST at game_start
IDLEP_NUM               = 0x9880        ; 1 at game_start (player 2 waits first)
IDLEP_FORM              = 0x98B0        ; 0x30 bytes, idle player's formation slot states (one per slot): bit 7 set =
                                        ; occupied, sprite family | color set; else state (swap_player_state)
IDLEP_TASKEN            = 0x98E0        ; 0x20 bytes, idle player's TASK_EN_CPU0 (init_tasks copies task_enable_init)

;; Players and scoring (CPU0)
BONUS_FIRST     = 0x9980        ; first extra ship score / 10000 from bonus_tab (test_show_dips); 0xFF none
BONUS_NEXT      = 0x9981        ; next extra ship step / 10000 (bits 0-6); bit 7: once only; 0xFF none
RANK_DIP        = 0x9984        ; DSWA & 3 (test_show_dips): 0 B Medium, 1 C Hard, 2 D Hardest, 3 A Easy (rank_chars;
                                ; MAME galaga.cpp DSWA Difficulty, bosco_dsw_r); diff_rows_tab / wave_idx_normal_tab row
SHIPS_DIP       = 0x9982        ; ships per game from DIP switches
SCORE_PENDING   = 0x9290        ; 16 counters of pending score adds (update_score, score_digit_tab)
TIMERS          = 0x92AC        ; 4 countdown timers, decremented every 32 frames by dec_timers; +0 wave_entry
TIMER_CAPTURE   = 0x92AD        ; TIMERS+1: capture sequence (fighter_captured sets 6, task_29 2; traced)
TIMER_SCREEN    = 0x92AE        ; TIMERS+2: stage start, results, attract, high score entry
TIMER_DELAY     = 0x92AF        ; TIMERS+3: game_start, round_end, delay_6, attract_14
FRAME_COUNT     = 0x92A0        ; +1 per frame (cpu1_task_scheduler); CPU0 boot/test write it for waits
TICK32_COUNT    = 0x92A1        ; +1 every 32 frames (FRAME_COUNT & 0x1F == 0)
TICK32_PHASE    = 0x92A2        ; even on the tick frame, odd otherwise; bit 0 = 0 -> dec_timers; bit 1 wing flap
SCREEN_FLIPPED  = 0x9215        ; CURRP_NUM & CABINET_DIP (cocktail flip), copy of FLIP_SCREEN
CABINET_DIP     = 0x9983        ; cocktail cabinet setting (DIP)
WAVE_BUF        = 0x8920        ; entry stream start (stage_setup)
WAVE_SLOT_PTR   = 0x92E0        ; next slot group in wave_slot_tab (build_waves)
WAVE_FIRE_INTERVAL = 0x92E2     ; wave definition +0: frames between fire checks (MR_FIRE_CNT reload)
WAVE_FIRE_MASK  = 0x92E3        ; wave definition +1: fire mask for entering enemies (MR_FIRE_MASK)

;; Per-task enable bytes (TASK_EN_CPU0 + n, TASK_EN_CPU1 + n)
TASKEN_COPY_SPRITES_HI  = 0x9001        ; CPU0 task 1
TASKEN_ATTRACT          = 0x9002        ; CPU0 task 2
TASKEN_DEMO             = 0x9003        ; CPU0 task 3
TASKEN_TRANSFORM        = 0x9004        ; CPU0 task 4 (transform_task)
TASKEN_DIFFIC           = 0x9005        ; CPU0 task 5
TASKEN_WAVE_ENTRY       = 0x9008        ; CPU0 task 8
TASKEN_BREATHE          = 0x9009        ; CPU0 task 9
TASKEN_SWAY             = 0x900A        ; CPU0 task 10
TASKEN_EXPLODE          = 0x900B        ; CPU0 task 11
TASKEN_OBJ_STATES       = 0x900C        ; CPU0 task 12
TASKEN_MOVE_ESHOTS      = 0x900D        ; CPU0 task 13
TASKEN_FORMATION_SLIDE  = 0x900E        ; CPU0 task 14
TASKEN_BLINK_UP         = 0x900F        ; CPU0 task 15
TASKEN_LAUNCH           = 0x9010        ; CPU0 task 16
TASKEN_CAPTURED         = 0x9011        ; CPU0 task 17
TASKEN_STARFIELD        = 0x9012        ; CPU0 task 18
TASKEN_MOVE_FIGHTER     = 0x9014        ; CPU0 task 20
TASKEN_CHECK_FIRE       = 0x9015        ; CPU0 task 21
TASKEN_DEC_TIMERS       = 0x9017        ; CPU0 task 23
TASKEN_BEAM_COLORS      = 0x9018        ; CPU0 task 24
TASKEN_BEAM_START       = 0x9019        ; CPU0 task 25
TASKEN_PULL             = 0x901C        ; CPU0 task 28
TASKEN_29               = 0x901D        ; CPU0 task 29
TASKEN_30               = 0x901E        ; CPU0 task 30 (task_null; hiscore_init writes 0x20 then 0, no effect)
TASKEN_COIN_CREDIT      = 0x901F        ; CPU0 task 31
TASKEN_COPY_SPRITES_LO  = 0x9021        ; CPU1 task 1
TASKEN_MOTION           = 0x9022        ; CPU1 task 2
TASKEN_MOVE_PSHOTS      = 0x9024        ; CPU1 task 4
TASKEN_FIGHTER_COLL     = 0x9025        ; CPU1 task 5 (fighter_collision)
TASKEN_KEYPAD_MON       = 0x9027        ; CPU1 task 7 (keypad_monitor)

;; Tractor beam
BEAM_STATE      = 0x928B        ; beam sequence state (beam_start clears; task_29)
BEAM_COL        = 0x928A        ; beam column (aim target, mcmd_f4_aim; beam_colors)
ENEMIES_LEFT    = 0x92A7        ; active objects counted by object_states (ENEMIES_CNT), including a captured fighter
                                ; in formation; 0 with wave_entry done ends the stage (round_check)

;; OBJ_STATE values (object_states, obj_state_tab)
OBJST_FORMATION    = 0x01       ; in formation
OBJST_TURN         = 0x02       ; turning upright into formation
OBJST_FLYING       = 0x03       ; flying a motion script
OBJST_EXPLODE      = 0x04       ; exploding
OBJST_SCORE        = 0x05       ; score sprite shown
OBJST_SHOT         = 0x06       ; player/enemy shot: bounds check only (obj_bounds); set by fire (0x1F76) and CPU1 enemy shot spawn (0x0D8D); trace O13
OBJST_ENTERING     = 0x07       ; launched by wave_entry
OBJST_BIG_EXPLODE  = 0x08       ; 2x2 explosion
OBJST_TO_FORMATION = 0x09       ; returning to formation
OBJST_INACTIVE     = 0x80       ; bit 7: slot unused
HIT_FLAGS       = 0x9200        ; per slot: bit 7 = hit, start_explosions starts the explosion; bits 0-6 = score sprite
                                ; shown by obj_explode at explosion end, 0x01 = none (CPU1 hit_explode 0x81, hit_set_flag
                                ; 0x80 | SPR_SCORE_*; trace hitflag34)
FIGHTER_LOST    = 0x9213        ; 1: fighter destroyed (CPU1 0x067d) or captured (0x1a7c); round_check

;; Starfield (05xx; task 18 starfield_scroll, trace SPEC.md O13)
STAR_SCROLL_ON  = 0x99B9        ; 0: starfield stationary; set at stage start, cleared at game start / by CPU1
STAR_SCROLL     = 0x99BE        ; SCROLL_X speed index 0-7, written to STAR_CTRL bits 0-2 by the CPU0 IRQ (7 = stationary)
STAR_REVERSE    = 0x99BA        ; nonzero during fighter capture (beam_pull_start .. beam_captured): stars 3 px/frame reverse
STAR_RAMP_MAX   = 0x99BB        ; ramp limit (0x40 at stage start, diff_star_ramp)
STAR_RAMP       = 0x99BC        ; ramp value, +1 per frame up to STAR_RAMP_MAX
STAR_PHASE      = 0x99BD        ; 6-bit phase; speed = bits 6-7 of STAR_RAMP + STAR_PHASE

;; Formation positions (formation_init; obj_formation_pos; trace SPEC.md O13)
FORM_COL_POS    = 0x9800        ; 10 column positions, one byte each at stride 2 (0x9800-0x9812)
FORM_ROW_POS    = 0x9814        ; 6 row positions: low byte, bit 8 (0x9814-0x981F)
FORM_DISP       = 0x9900        ; 16 x [displacement from home][formation_coords byte], same offsets as FORM_COL_POS /
                                ; FORM_ROW_POS; sway / breathe add to both pages; sway reverses at col 0 0x20 / 0xE0
BREATHE_PAT     = 0x9920        ; 16 bytes from breathe_pat_tab (formation_breathe); breathe_cols rotates one per column / row,
                                ; set bit = move by 1 (trace ram99_form)
SLIDE_STEP      = 0x99B4        ; formation_slide: bit 7 = slide in, low bits count to 0x7E

;; 51xx input buffer (NMI, 06xx read; SPEC.md O15, traces test_mode/test_flow)
IO51_BUF        = 0x99B5        ; 3 bytes. Game mode: +0 credits. Switch mode: +0 test switch (bit 7, 0 = on)
                                ; and buttons, +1/+2 player 1/2 inputs. +0 = 0xBB on service switch change

;; High score table and entry (hs_entry; SPEC.md O15, trace hs_entry)
HS_SCORE_PTR    = 0x8A00        ; word: player's score digits in tile RAM (0x83FD P1, 0x83E8 P2)
HS_JOY_LAST     = 0x8A02        ; last joystick direction value
HS_REPEAT       = 0x8A03        ; auto-repeat counter, 0xFD on direction change
HS_INITIAL_PTR  = 0x8A04        ; word: next initial slot in HS_INITIALS
HS_CURSOR       = 0x8A10        ; tilemap low byte of the current initial (0x81xx code, 0x85xx color)
HS_RANK         = 0x8A11        ; rank of the new entry, 1-5
HS_SCORES       = 0x8A20        ; 5 x 6 digit chars (from hiscore_init); entry n ends at 0x8A25 + 6(n-1)
HS_INITIALS     = 0x8A3E        ; 5 x 3 chars
HS_SCORE_LEN    = 0x06          ; HS_SCORES entry length (D52)
HS_INIT_LEN     = 0x03          ; HS_INITIALS entry length (D52)

;; Service mode (test_mode_loop; SPEC.md O15, trace test_mode)
TEST_SOUND      = 0x9270        ; selected sound number 0-17
TEST_SEQ_POS    = 0x9271        ; position in input_seq
TEST_TIMER      = 0x9272        ; word: countdown for the bookkeeping display (not initialised at boot)

;; Bookkeeping since power-on (cleared at reset cold_start, kept across the RAM test; shown in
;; service mode by test_show_bookkeeping; SPEC.md O16, trace gg1_1_misc). All BCD, high byte first.
BK_PLAYS        = 0x99E0        ; word: games played (+1 per 1-player game, +2 per 2-player game)
BK_SCORE        = 0x99E2        ; 4 bytes: total score / 10 (add_score_total at game over)
BK_TIME         = 0x99E6        ; 3 bytes seconds + 0x99E9 frames 0-59: play time (coin_credit_task)
BK_BONUS        = 0x99EA        ; word: extra ships awarded

;; Fighter hit test (CPU1 fighter_collision; trace cpu1_rest)
FIGHTER_HIT     = 0x99BF        ; 1 = fighter hit this frame (fighter_hit_scan), cleared by fighter_hit_check

;; Sound engine (CPU2 sound_update / sound_play_* / stream_step; from code, user-accepted 2026-12-03).
;; Arrays: SND_TICK, SND_POS indexed by stream; SND_TRIG, SND_ACTIVE indexed by sound (SND_INDEX).
SND_NSTREAMS    = 0x9A76        ; SND_ENTRY+1: streams left in the current sound
SND_VOICE       = 0x9A77        ; SND_ENTRY+2: WSG voice 0-2 of the current stream
SND_STREAM_END  = 0x9A78        ; set by voice_off at stream end (0xFF); clears SND_ACTIVE of the sound
SND_POS         = 0x9A30        ; per stream: byte offset of the current note (+2 per note)
SND_ACTIVE      = 0x9AC0        ; per sound: 1 while playing
SND_V0_FREQ     = 0x9A61        ; WSG copy voice 0: frequency nibbles (0x6811-0x6814)
SND_V0_VOL      = 0x9A65        ; voice 0 volume (0x6815)
SND_V1_FREQ     = 0x9A66        ; voice 1 frequency (0x6816-0x6819)
SND_V1_VOL      = 0x9A6A        ; voice 1 volume (0x681A)
SND_V2_FREQ     = 0x9A6B        ; voice 2 frequency (0x681B-0x681E)
SND_V2_VOL      = 0x9A6F        ; voice 2 volume (0x681F)
SND_COIN_ADD    = 0x9A79        ; credits added (BCD, CPU0 0x0A1A); added to trigger 0x9AA8 (coin sound repeats)
SND_BEAM_VOL    = 0x9A7C        ; sound 5: voice 2 volume, steps down from 0x0C every 6 calls
SND_PULL_WAVE   = 0x9A7D        ; sound 6: waveform number, +1 every 0x1C calls
SND_BEAM_DIV    = 0x9A7E        ; sound 5: call counter 0-5
SND_PULL_DIV    = 0x9A7F        ; sound 6: call counter 0-0x1B
SND_SWEEP_SEL   = 0x9A80        ; last CPU0 0x9211; change restarts the sweep (sweep_a, or sweep_b for 0xFF)
SND_SWEEP_STEP  = 0x9A81        ; sweep table step, +1 every 0x22 ticks
SND_SWEEP_DELTA = 0x9A84        ; word: frequency increment per tick
SND_SWEEP_FREQ  = 0x9A86        ; word: current sweep frequency (voice 0)
SND_MUTE        = 0x9AB7        ; nonzero: sound_update clears all triggers and SND_ACTIVE (game_start writes 3)

;; Sound triggers SND_TRIG + n (CPU0/CPU1 set, CPU2 sound_update plays sound n; SPEC.md O17).
;; Names from the writing game event (traces snd_trig with play2, chal_stage, hs_entry, extra_ship);
;; "code" = writer from code only. Not confirmed by listening.
SND_BOSS_KILL   = 0x9AA1        ; 0x01 boss destroyed (second hit)
SND_BUTTERFLY_KILL = 0x9AA2     ; 0x02 butterfly destroyed
SND_BEE_KILL    = 0x9AA3        ; 0x03 bee destroyed
SND_BOSS_HIT    = 0x9AA4        ; 0x04 boss first hit
SND_BEAM        = 0x9AA5        ; 0x05 tractor beam
SND_BEAM_PULL   = 0x9AA6        ; 0x06 fighter pulled into the beam
SND_CAPTIVE_KILL = 0x9AA7       ; 0x07 hit on color set 7 (captured fighter) (code)
SND_COIN        = 0x9AA8        ; 0x08 coin, repeated per credit added (SND_COIN_ADD) (code)
SND_CAPTURED    = 0x9AA9        ; 0x09 fighter captured
SND_EXTRA_SHIP  = 0x9AAA        ; 0x0A extra ship awarded
SND_GAME_START  = 0x9AAB        ; 0x0B game start music
SND_TOP_SCORE   = 0x9AAC        ; 0x0C rank-1 high score music
SND_CHAL_START  = 0x9AAD        ; 0x0D challenging stage start
SND_CHAL_RESULT = 0x9AAE        ; 0x0E challenging stage result (not perfect)
SND_SHOT        = 0x9AAF        ; 0x0F player shot
SND_HISCORE     = 0x9AB0        ; 0x10 high score entry, ranks 2-5 (code)
SND_RESCUE      = 0x9AB1        ; 0x11 captured fighter freed; cleared by task_29
SND_TRANSFORM   = 0x9AB2        ; 0x12 set by transform_task (type 4-6); CPU2 plays sound 0x12, clears it (trace transform)
SND_DIVE        = 0x9AB3        ; 0x13 enemy dive
SND_CHAL_PERFECT = 0x9AB4       ; 0x14 challenging stage, all 40 hit (code)
SND_BADGE       = 0x9AB5        ; 0x15 stage badge tick
SND_TOP_SCORE_2 = 0x9AB6        ; 0x16 second part of the top score music (set by CPU2)

;; 54xx explosion request (CPU1 fighter_explode sets; CPU0 NMI sends io06xx_nmi_data to the 54xx)
EXPL54_REQ      = 0x9AB9

;; Formation breathing direction (formation_breathe): 0x01 / 0xFF; CPU2 sweep_a / sweep_b (SND_SWEEP_SEL)
BREATHE_DIR     = 0x9211

;; CPU1 keypad monitor (keypad_monitor, CPU1 task 7; trace keypad, T11 read overrides)
MON_CURSOR      = 0x89E0        ; nibble position 5..0 (5-4 address high, 3-2 address low, 1-0 data)
MON_DATA        = 0x89E1        ; data byte at MON_ADDR (written to memory on each data nibble)
MON_ADDR        = 0x89E2        ; word: address
MON_KEYS        = 0x89E4        ; 5 rows x 4 frames of samples (0x89E4-0x89F7), row n at +4n, newest first

;; Boss attack group (try_launch_boss, add_escort, launch_queued_attacks; trace attack_rec)
ATTACK_QUEUE    = 0x92CA        ; 4 x [slot | bit 7 side flag][CPU1 motion script word]; slot 0xFF = free
GAMEPLAY_ON     = 0x920B        ; 0 scripted demo / credit; 1 demo 2, 3 game (stage start): formation positions,
                                ; enemy fire mask, gated launches, dive script mscr_boss_dive (only tested for 0)
CHAL_BONUS      = 0x9284        ; 2 bytes from chal_bonus_tab: [100-point count][0x80 | score sprite] (stage_setup)
CHAL_GROUP_LEFT = 0x92A8        ; in-flight kills left in the current challenging group (8 at each wave break; bonus at 0)
FIRE_MASK_DIFF  = 0x92C8        ; enemy fire mask from diff_tab_c0 by ENEMIES_LEFT; MR_FIRE_MASK while GAMEPLAY_ON

;; Enemy transform (transform_task, CPU0 task 4; CPU1 hit_xform_count; trace transform)
XFORM_LEFT      = 0x99B0        ; kills left (3); bonus at 0; also decremented by kills of extra entering enemies
                                ; in slots 0x38-0x3E (CPU1 hit_xform_check); results screen scratch (0x0AA5)
XFORM_BONUS     = 0x99B1        ; 2 bytes from xform_bonus_tab: [100-point count][0x80 | score sprite]
XFORM_ENEMY_MAX = 0x99CA        ; pick only while ENEMIES_LEFT is below (load_diff_params)

;; Beam / capture state (RAM map pass D41 batch 2; trace ram92_beam with boss_dive)
FIGHTER_CAUGHT  = 0x920D        ; 1: current beam caught the fighter (pull_fighter); 0 at beam start; beam end selects capture
PULL_ACTIVE     = 0x928D        ; non-zero: pull_fighter / rotate_step move the ship (beam start, CPU1 rescue, task_29)
BEAM_STEP_TIMER = 0x928C        ; frames to the next BEAM_STATE step (beam_colors); 0x40 = hold at full length
CAPTURE_MSG     = 0x928E        ; 1 at capture end (beam_captured); fighter_captured prints the message and clears it

;; Attract / demo state (RAM map pass D41 batch 3; trace ram92_demo)
DEMO_COUNT      = 0x9207        ; wait / move counter of the current demo element (demo_step)
DEMO_TARGET     = 0x9209        ; slot whose x the demo fighter follows (demo ops 0/1)
ATTRACT_LINE    = 0x9205        ; attract score table line 1-5 (attract_spawn); spawns from 3

;; Formation / fighter / shot state (RAM map pass D41 batch 4; trace ram92_fighter with play)
FORM_PHASE      = 0x920F        ; formation_sway: direction (0 = +1, else -1; 1 at column 0x20, 0 at 0xE0, cleared at
                                ; sway end); formation_breathe: step 0x01-0x1F, bit 7 = direction; init SCREEN_FLIPPED
FIGHTER_INTACT  = 0x9217        ; fighter_collision copies TASKEN_MOVE_FIGHTER; 0 at main fighter loss (CPU1 coll_fighter_lost);
                                ; fighter_explode sets FIGHTER_LOST only when 0 (dual partner loss keeps it)
FIGHTER_STEP_ALT = 0x92A3       ; move_fighter_dir: toggles bit 0 each call, step 1 / 2 (1.5 px/frame); 0 without input;
                                ; first game value 0xEA / 0xEB: boot RAM test residue (ram_1k_write, not cleared; trace step_alt)
SHOT1_VEC       = 0x92A4        ; SLOT_SHOT1 vector (fire_shot, move_shot): bits 0-2 step, bit 7 axis swap (other axis
                                ; 6), bits 6/5 negate, bit 3 CURRP_DUAL_FIGHTER; 0xE0 = vertical. Non-0xE0 only for shots
                                ; fired during the beam pull spin (pull_fighter; fire enabled until y 0xE6 / 0x7A);
                                ; trace shot_vec boss_dive: 0x04, 0x64 with SPR_SHOT_DIAG
SHOT2_VEC       = 0x92A5        ; SLOT_SHOT2 vector, as SHOT1_VEC

;; Motion count, stage hits, launch timers (RAM map pass D41 batch 5; trace ram92_stage with chal_stage / play)
MOT_ACTIVE_CNT  = 0x9286        ; motion_obj counts active MOT_RECS (+19 bit 0) during the pass
MOT_ACTIVE      = 0x9287        ; active MOT_RECS of the previous pass (0-12): fighter_place / show_results / wave_entry
                                ; wait for 0; timer launches held while >= MOT_ACTIVE_MAX; task_29 ORs it into PULL_ACTIVE
MOT_LOOP        = 0x9289        ; motion_task record loop counter (12)
STAGE_HITS      = 0x9288        ; 0 at stage_init; +1 per enemy killed in flight (not OBJ_STATE 1/2), all stages (CPU1 hit_in_flight, with CHAL_GROUP_LEFT; trace hit_flag); "NUMBER OF HITS",
                                ; 0x28 = perfect (resume_play); boot_exit: 3-byte 06xx read scratch
ENEMIES_LOW     = 0x92AA        ; 1: ENEMIES_LEFT < ENEMIES_LOW_MAX and TASKEN_CHECK_FIRE (cpu1_task_scheduler); launch reloads 2,
                                ; SND_DIVE (mcmd_f9), mcmd_fa condition. Near stage end: repeat dives (FA: exit and re-enter at
                                ; top instead of returning to formation), F9 SND_DIVE, launch reloads 2, SND_BREATHE 0. 0 while
                                ; fire is disabled (fighter lost / captured); also 1 briefly at stage start during wave entry
                                ; (trace enemies_low, boss_dive)
LAUNCH_T_BOSS   = 0x92C0        ; launch countdowns, -1 every 16 frames (lq_timers); at 0 reload from +4 and launch:
LAUNCH_T_BUTTERFLY = 0x92C1     ;   beam boss choice (lq_boss) / one dive from slots 0x40-0x5E (lq_butterflies) /
LAUNCH_T_BEE    = 0x92C2        ;   one dive from slots 0x08-0x2E (lq_bees)
LAUNCH_R_BOSS   = 0x92C4        ; reloads from diff_tab_c1 / c2 / c3 (difficulty_update)
LAUNCH_R_BUTTERFLY = 0x92C5
LAUNCH_R_BEE    = 0x92C6

;; Enemy count, enemy shot steps, 51xx setup (RAM map pass D41 batch 6; trace ram92_rest with play)
ENEMIES_CNT     = 0x92A6        ; object_states_part count accumulator; obj_count_swap moves it to ENEMIES_LEFT and clears it
ESHOT_DX        = 0x92B0        ; 8 x 2 bytes, enemy shot slots 0x68-0x76 at (slot + 8) & 0x0F: [x step, bit 7 =
                                ; direction][accumulator]; CPU1 fire_rate_store at shot spawn, CPU0 move_enemy_shots
IO51_SETUP      = 0x9280        ; boot only, 8 bytes: io51xx_coin_init with +1..+4 from coinage_tab (0 free play),
                                ; sent by boot_exit (06xx cmd 0xE1); +8..+10 3-byte readback (overlaps SPAWN_PTR ..)

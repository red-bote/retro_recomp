;;=============================================================================
;; hw.inc: Galaga hardware equates, common to all three CPUs.
;; Source: MAME src/mame/namco/galaga.cpp (address map, memory map notes).
;;=============================================================================

;; DIP switches (read): offset n returns bit0 = DSW B bit n, bit1 = DSW A bit n
DSW_BASE        = 0x6800

;; Namco WSG sound registers (write)
WSG_BASE        = 0x6800
WSG_WAVE0       = 0x6805        ; voice 0 waveform (offset 0x05 + 5*voice; MAME namco.cpp pacman_sound_w)
WSG_WAVE1       = 0x680A        ; voice 1 waveform
WSG_WAVE2       = 0x680F        ; voice 2 waveform
WSG_FREQ0       = 0x6810        ; 0x6810-0x681F: frequency nibbles and volume, voices 0-2 (copy SND_WSG_REGS)

;; Misc latch LS259 at 3C (write, D0)
LATCH_IRQ1      = 0x6820        ; CPU0 IRQ enable/acknowledge
LATCH_IRQ2      = 0x6821        ; CPU1 IRQ enable/acknowledge
LATCH_NMION     = 0x6822        ; CPU2 NMI enable
LATCH_RESET     = 0x6823        ; 0 = hold CPU1, CPU2, 51xx, 54xx in reset
WATCHDOG        = 0x6830        ; watchdog reset

;; 51xx joystick byte as seen by move_fighter_dir (MAME galaga.cpp IN1: 0x02 right, 0x08 left, active low;
;; SPEC.md change log 2026-12-09 D1): value with one direction pressed, or none
JOY_HOLD        = 0x0A          ; no direction pressed (both bits high)
JOY_DIR_R       = 0x08          ; right pressed (bit 1 low): FIGHTER_POSN increases (not flipped)
JOY_DIR_L       = 0x02          ; left pressed (bit 3 low): FIGHTER_POSN decreases

;; Namco 06xx custom I/O interface
IO_06XX_DATA    = 0x7000        ; 0x7000-0x70FF
IO_06XX_CTRL    = 0x7100

;; Video
TILE_RAM        = 0x8000        ; 0x8000-0x83FF codes, 0x8400-0x87FF colors
COLOR_RAM       = 0x8400        ; color set per tile, TILE_RAM + 0x400
;; Tile position expression bases (SPEC.md D43; MAME galaga.cpp tilemap_scan, ROT90). Screen x 0-27
;; left to right, y 0-35 top to bottom; code + 1 = x - 1 in rows 0-1 / 34-35, code - 0x20 = x + 1 in
;; the playfield. Not substituted by value (machine.py EQU_NO_AUTO); written by gen.py hint txy.
TILE_PF         = 0x839E        ; y 2-33:  TILE_PF-x*0x20+y
TILE_TOP        = 0x83DD        ; y 0-1:   TILE_TOP-x+y*0x20
TILE_BOT        = 0x7BDD        ; y 34-35: TILE_BOT-x+y*0x20 (color RAM: +0x400)
RAM1            = 0x8800        ; 0x8800-0x8BFF shared work RAM
RAM2            = 0x9000        ; 0x9000-0x93FF shared work RAM
RAM3            = 0x9800        ; 0x9800-0x9BFF shared work RAM
SPRITE_CODE     = 0x8B80        ; +0 sprite code (b0-6), +1 color (b0-5)
SPRITE_POSN     = 0x9380        ; +0 Y (256-y), +1 X low
SPRITE_CTRL     = 0x9B80        ; +0 b0 flipx b1 flipy b2 dblw b3 dblh, +1 X msb (b0-1)

;; Video latch LS259 at 5K (write, D0)
STAR_CTRL       = 0xA000        ; 0xA000-0xA005 05xx starfield control
FLIP_SCREEN     = 0xA007

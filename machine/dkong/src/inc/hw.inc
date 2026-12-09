;; Donkey Kong main CPU hardware addresses (MAME src/mame/nintendo/dkong.cpp:793-813; SPEC.md section 3).
SPRITE_RAM      = 0x7000        ; sprite RAM 0x7000-0x73FF (DMA source / sprite set 1)
VIDEO_RAM       = 0x7400        ; tile RAM 0x7400-0x77FF
DMA_8257        = 0x7800        ; i8257 DMA controller registers 0x7800-0x780F
IN0             = 0x7C00        ; read: IN0 (player 1); write: sound latch (ls175.3d)
IN1             = 0x7C80        ; read: IN1 (player 2)
IN2             = 0x7D00        ; read: IN2 (coins, start); write 0x7D00-0x7D07: sound signals (bit 0)
DSW0            = 0x7D80        ; read: DIP switches; write: sound CPU IRQ
FLIP_SCREEN     = 0x7D82        ; flip screen
SPRITE_BANK     = 0x7D83        ; sprite bank
NMI_MASK        = 0x7D84        ; NMI enable
DMA_DRQ         = 0x7D85        ; i8257 DRQ0 / DRQ1
PALETTE_BANK    = 0x7D86        ; palette bank bits 0x7D86-0x7D87

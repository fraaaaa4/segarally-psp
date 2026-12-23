// The pause menu's pictures (race_art.h, tools/make_race_art.py): 256 colours, then 512 x 256 dots.
.section .rodata
.balign 64
.globl race_art
race_art:
.incbin "race_art.bin"

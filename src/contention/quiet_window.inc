
/* Flags: bit 0 aligns after cache preparation; bit 1 stops VI before
 * priming and scoring. The guard supplies blanked geometry and a long line.
 * Timeout returns an invalid receipt; the C wrapper restores refresh. */
.macro quiet_line_align flag,address,old,new,counter,cache_case
    beqz \flag,.Lline_done\@
     nop
    lui \address,0xa440
    lw \old,0x10(\address)
    andi \old,\old,0x3fe
    li \counter,4096
.Lline_wait\@:
    lw \new,0x10(\address)
    andi \new,\new,0x3fe
    bne \new,\old,.Lline_done\@
     addiu \counter,\counter,-1
    bnez \counter,.Lline_wait\@
     nop
    .if \cache_case
    jr $t9
     move $v0,$zero
    .else
    sw $zero,8($a3)
    sw $zero,12($a3)
    jr $ra
     nop
    .endif
.Lline_done\@:
    andi \new,\flag,2
    beqz \new,.Lstop_done\@
     nop
    sw $zero,0(\address)
.Lstop_done\@:
.endm

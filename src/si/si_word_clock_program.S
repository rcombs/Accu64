#include "si_word_clock_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.19.si_word_clock,"a",@progbits
    .balign 32
    .globl sic_image, sic_end, sic_load, sic_first, sic_second, sic_route, sic_gap
    .globl sic_opcodes, sic_close, sic_pif_load, sic_pif_close

    .macro sic_triplet first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro sic_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

sic_image:
    /* a0: work record, a1: source, a2: refresh age and quiet Count,
       a3: phase. Finish stack writes before filling the image. */
    daddiu  $sp,$sp,-48
    sd      $s1,0($sp)
    sd      $s2,8($sp)
    sd      $s3,16($sp)
    sd      $s4,24($sp)
    sd      $s5,32($sp)
    sd      $s6,40($sp)
    srl     $s2,$a2,16
    andi    $a2,$a2,0xffff
    li      $t0,SIC_CODE
    addiu   $t1,$t0,sic_end-sic_image
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm
     nop
    lui     $t8,0xa480
    lui     $t9,0xa430
    lw      $t0,24($t8)
    lw      $t1,8($t9)
    sw      $t0,SIC_PRE_STATUS($a0)
    sw      $t1,SIC_PRE_MI($a0)
    andi    $t0,$t0,0x1003
    andi    $t1,$t1,2
    or      $t0,$t0,$t1
    bnez    $t0,.Lrestore
     nop
    mfc0    $t0,$9
    sw      $t0,SIC_QUIET_START($a0)
.Lquiet:
    mfc0    $t1,$9
    subu    $t1,$t1,$t0
    sltu    $t1,$t1,$a2
    bnez    $t1,.Lquiet
     nop

    /* Match the rising refresh BANK bracket and bound the wait. */
    lui     $a2,0xa470
    lw      $t5,16($a2)
    mfc0    $t8,$9
    ori     $t7,$zero,SIC_RI_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
.Ledge:
    mfc0    $t2,$9
    lw      $t6,16($a2)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,.Lwait
     and    $t7,$t6,$t9
    bnez    $t7,.Lgot_edge
     nop
.Lwait:
    subu    $t7,$t3,$t8
    bltz    $t7,.Ledge
     move   $t5,$t6
    b       .Lrestore
     nop
.Lgot_edge:
    /* Count modulo three changes at wrap. If this edge would put the
       phase gate there, use the next rising edge within the same wait. */
    addu    $t7,$t3,$s2
    addiu   $t7,$t7,128
    sltu    $t7,$t7,$t3
    bnez    $t7,.Ledge
     move   $t5,$t6
    sw      $t2,SIC_RI_LO($a0)
    sw      $t3,SIC_RI_HI($a0)
    sw      $t6,SIC_RI_BEFORE($a0)
    addu    $t3,$t3,$s2
    li      $a2,SIC_PIF_WORD
    move    $v0,$zero
    move    $v1,$zero
    move    $s1,$zero
    sync
.Lage:
    mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,.Lage
     nop
    li      $t9,SIC_CODE
    addiu   $t9,$t9,.Lphase-sic_image+20
    accu_count_phase_jump
.Lphase:
    .space 20,0
    b       .Lopen
     nop

.Lopen:
    /* VR4300 UM §§4.3, 4.6.7 and 6.3.3. The two independent Count
       observations resolve half Count around the fixed load and use. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
sic_load:
    nop
sic_first:
    nop
sic_second:
    nop
sic_close:
    sic_triplet $t3,$t4,$t5
sic_route:
    b       .Lsave
     nop
sic_gap:
    b       .Lpif_issue
     nop
    .space 4 * SIC_MAX_GAP,0
.Lpif_issue:
    sic_triplet $t6,$t7,$t8
sic_pif_load:
    lw      $s3,0($a2)
    andi    $s2,$s3,0xffff
sic_pif_close:
    sic_triplet $s4,$s5,$s6
    sic_save SIC_PIF_ISSUE,$t6,$t7,$t8
    sic_save SIC_PIF_CLOSE,$s4,$s5,$s6
    sw      $s3,SIC_PIF_VALUE($a0)
    sw      $s2,SIC_PIF_USE($a0)
.Lsave:
    sic_save SIC_OPEN,$t0,$t1,$t2
    sic_save SIC_CLOSE,$t3,$t4,$t5
    sw      $v0,SIC_VALUE($a0)
    sw      $v1,SIC_USE($a0)
    sw      $s1,SIC_INDEPENDENT($a0)
    lui     $t8,0xa470
    lui     $t9,0xa480
    lw      $t0,16($t8)
    lw      $t1,24($t9)
    lui     $t9,0xa430
    lw      $t2,8($t9)
    sw      $t0,SIC_RI_AFTER($a0)
    sw      $t1,SIC_POST_STATUS($a0)
    sw      $t2,SIC_POST_MI($a0)
.Lrestore:
    ld      $s1,0($sp)
    ld      $s2,8($sp)
    ld      $s3,16($sp)
    ld      $s4,24($sp)
    ld      $s5,32($sp)
    ld      $s6,40($sp)
    jr      $ra
     daddiu $sp,$sp,48
    .balign 32
sic_end:
sic_opcodes:
    lw      $v0,0($a1)
    andi    $v1,$v0,0xffff
    addiu   $s1,$s1,1
    .set pop

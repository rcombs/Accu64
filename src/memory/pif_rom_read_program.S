#include "pif_rom_read_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.180.pif_rom_read,"a",@progbits
    .balign 32
    .globl prr_image, prr_end, prr_first, prr_second, prr_opcodes

    .macro prr_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro prr_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

    /* Return the enclosing VI_CURRENT transition in t2/t6 and the
       new line in t5. The caller has already warmed the image. */
    .macro prr_line restore,tries,width
    lui     $t0,0xa440
    li      $t1,\tries
    mfc0    $t2,$9
    lw      $t3,16($t0)
.Lprr_line\@:
    mfc0    $t4,$9
    lw      $t5,16($t0)
    mfc0    $t6,$9
    addiu   $t1,$t1,-1
    beqz    $t1,\restore
     addiu  $t7,$t3,2
    bne     $t5,$t7,.Lprr_next\@
     addiu  $t7,$t5,-64
    sltiu   $t7,$t7,417
    beqz    $t7,.Lprr_next\@
     subu   $t7,$t6,$t2
    sltiu   $t7,$t7,\width+1
    bnez    $t7,.Lprr_edge\@
     nop
.Lprr_next\@:
    move    $t3,$t5
    b       .Lprr_line\@
     move   $t2,$t4
.Lprr_edge\@:
    .endm

    .macro prr_setup image,end,restore,prepare=
    /* a0: work, a1/a2: tested address or zero, a3: exact gap loop count.
       All stack accesses and I-cache fills precede the last SI status read. */
    daddiu  $sp,$sp,-48
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    li      $t0,PRR_CODE
    addiu   $t1,$t0,\end-\image
1:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lui     $s3,0xa480
    lui     $s4,0xa430
    li      $s5,PRR_PIF_RAM
    lw      $s0,24($s3)
    lw      $s1,8($s4)
    mfc0    $s2,$9
    andi    $t0,$s0,0x1003
    andi    $t1,$s1,2
    or      $t0,$t0,$t1
    bnez    $t0,\restore
     ori    $t2,$zero,PRR_QUIET
2:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t0,$t0,$t2
    bnez    $t0,2b
     nop

    .ifnb \prepare
    \prepare \restore
    .endif

    /* The settled PIF RAM close anchors the SI grid as in #559.
       VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. Keep all stamps in
       registers through the final close. */
    prr_taps $t0,$t1,$t2
    lw      $t3,0($s5)
    or      $t3,$t3,$zero
    prr_taps $t4,$t5,$t6
    .endm

    .macro prr_restore_registers
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    .endm

prr_image:
    prr_setup prr_image,prr_end,.Lrestore
.Lgap:
    bnez    $a3,.Lgap
     addiu  $a3,$a3,-1
    nop
    prr_taps $t7,$t8,$t9
prr_first:
    or      $v0,$zero,$zero
    andi    $s5,$v0,0xffff
prr_second:
    or      $v1,$zero,$zero
    andi    $a3,$v1,0xffff
    prr_taps $a1,$a2,$at

    /* The two LW/use slots are contiguous. Measure their combined
       return before touching SI_STATUS, MI or packet memory. */
    prr_save PRR_ANCHOR_OPEN,$t0,$t1,$t2
    prr_save PRR_ANCHOR_CLOSE,$t4,$t5,$t6
    prr_save PRR_OPEN,$t7,$t8,$t9
    prr_save PRR_CLOSE,$a1,$a2,$at
    sw      $t3,PRR_ANCHOR_VALUE($a0)
    sw      $s5,PRR_FIRST_USE($a0)
    sw      $a3,PRR_SECOND_USE($a0)
    sw      $v0,PRR_FIRST_VALUE($a0)
    sw      $v1,PRR_SECOND_VALUE($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PRR_POST_STATUS($a0)
    sw      $t1,PRR_POST_MI($a0)
    sw      $t2,PRR_POST_COUNT($a0)
.Lrestore:
    sw      $s0,PRR_PRE_STATUS($a0)
    sw      $s1,PRR_PRE_MI($a0)
    sw      $s2,PRR_QUIET_START($a0)
    prr_restore_registers
    jr      $ra
     daddiu  $sp,$sp,48
    .balign 32
prr_end:
prr_opcodes:
    lw      $v0,0($a1)
    lw      $v1,0($a2)

#include "pif_sp_store_runner.inc"
#include "pif_word_chain_runner.inc"
#include "pif_register_read_runner.inc"
    .set pop

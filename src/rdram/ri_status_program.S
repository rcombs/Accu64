#include "ri_status_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_ris_image, accu_ris_end, accu_ris_snapshot, accu_ris_access
    .globl accu_ris_load, accu_ris_clear
accu_ris_image:

    .macro warm_sampler
    li      $t0,RIS_CODE
    addiu   $t1,$t0,RIS_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    .endm

    .macro snapshot_word result, previous
    lw      \previous,0($a1)
    lw      \result,0($t0)
    addu    $t0,$t0,$a3
    .endm

/* Save values in physical read order. Only the start address and stride
 * change between the forward and reverse visits. */
accu_ris_snapshot:
    warm_sampler
    lui     $t0,0xa470
    beqz    $a2,2f
     ori    $a3,$zero,4
    addiu   $t0,$t0,28
    addiu   $a3,$zero,-4
2:  mfc0    $v0,$9
    snapshot_word $t2,$t1
    snapshot_word $t3,$a2
    snapshot_word $t4,$a2
    snapshot_word $t5,$a2
    snapshot_word $t6,$a2
    snapshot_word $t7,$a2
    snapshot_word $t8,$a2
    snapshot_word $t9,$v1
    mfc0    $a3,$9
    sw      $t1,RIS_SNAP_FIRST($a0)
    sw      $v1,RIS_SNAP_LAST($a0)
    sw      $v0,RIS_SNAP_LO($a0)
    sw      $a3,RIS_SNAP_HI($a0)
    sw      $t2,RIS_SNAP_WORDS+0($a0)
    sw      $t3,RIS_SNAP_WORDS+4($a0)
    sw      $t4,RIS_SNAP_WORDS+8($a0)
    sw      $t5,RIS_SNAP_WORDS+12($a0)
    sw      $t6,RIS_SNAP_WORDS+16($a0)
    sw      $t7,RIS_SNAP_WORDS+20($a0)
    sw      $t8,RIS_SNAP_WORDS+24($a0)
    jr      $ra
     sw     $t9,RIS_SNAP_WORDS+28($a0)

    .balign 32
/* a0 = sample, a1 = LW address, a2 = inherited mode with selected
 * clock-stop bits cleared, a3 = ERROR clear word.
 * US6239810B1 Fig. 37G describes the ERROR write as a clear. The two
 * raw reads after the stimulus measure persistence before either clear
 * word can change the latch. No memory report store occurs until MODE
 * is restored. SGI rcp.h defines STOP_T and STOP_R at bits 2 and 3. */
accu_ris_access:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    move    $s0,$a0
    lui     $s1,0xa470
    warm_sampler
    lw      $s2,0($s1)
    sll     $a3,$a3,0
    bltz    $a3,5f               /* Inherited latch visitor. */
     nop
    sw      $zero,24($s1)
5:  sync
    lw      $s5,24($s1)
    lw      $s6,8($s1)
    mfc0    $s7,$9
accu_ris_load:
    lw      $fp,0($a1)
    or      $fp,$fp,$zero
    mfc0    $t0,$9
    lw      $t1,24($s1)
    lw      $t2,8($s1)
    lw      $t3,24($s1)
    lw      $t4,8($s1)

    beq     $s2,$a2,3f
     nop
    sw      $a2,0($s1)
3:  sync
    lw      $t5,0($s1)
    lw      $t6,24($s1)
    lw      $t7,8($s1)
    mfc0    $s4,$9
    bltz    $a3,6f
     nop
accu_ris_clear:
    sw      $a3,24($s1)
6:  sync
    mfc0    $t8,$9
    lw      $t9,24($s1)
    lw      $v0,8($s1)
    beq     $s2,$a2,4f
     nop
    sw      $s2,0($s1)
4:  sync
    lw      $v1,0($s1)

    sw      $s5,RIS_ERROR_BEFORE($s0)
    sw      $s6,RIS_CURRENT_BEFORE($s0)
    sw      $s7,RIS_LOAD_LO($s0)
    sw      $fp,RIS_VALUE($s0)
    sw      $t0,RIS_LOAD_HI($s0)
    sw      $t1,RIS_ERROR_AFTER($s0)
    sw      $t2,RIS_CURRENT_AFTER($s0)
    sw      $t3,RIS_ERROR_REPEAT($s0)
    sw      $t4,RIS_CURRENT_REPEAT($s0)
    sw      $s2,RIS_MODE_ORIGINAL($s0)
    sw      $t5,RIS_MODE_APPLIED($s0)
    sw      $t6,RIS_ERROR_MODE($s0)
    sw      $t7,RIS_CURRENT_MODE($s0)
    sw      $s4,RIS_CLEAR_LO($s0)
    sw      $t8,RIS_CLEAR_HI($s0)
    sw      $t9,RIS_ERROR_CLEAR($s0)
    sw      $v0,RIS_CURRENT_CLEAR($s0)
    sw      $v1,RIS_MODE_RESTORED($s0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    jr      $ra
     daddiu $sp,$sp,80

    .space RIS_CODE_BYTES-(.-accu_ris_image)
accu_ris_end:
    .set pop

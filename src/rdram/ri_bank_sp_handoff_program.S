#include "ri_bank_sp_handoff_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.ri_bank_sp_handoff_worker,"a",@progbits
    .balign 32
    .globl rbsh_image, rbsh_end, rbsh_first, rbsh_second

    .macro rbsh_wait anchor, offset
    addiu   $k1,\anchor,\offset
1:  mfc0    $k0,$9
    subu    $k0,$k0,$k1
    bltz    $k0,1b
     nop
    .endm

    /* DMA_BUSY clear is the completion witness described in the RSP
       Programmer's Guide, DMA Wait. Keep RI reads outside this loop. */
    .macro rbsh_complete issue, first_busy, close, busy
    sync
    lw      \first_busy,0($s7)
    move    \busy,\first_busy
1:  mfc0    \close,$9
    beqz    \busy,2f
     subu   $k0,\close,\issue
    sltiu   $k0,$k0,RBSH_BUSY_LIMIT
    beqz    $k0,.Lbusy_timeout
     nop
    b       1b
     lw     \busy,0($s7)
2:
    .endm

rbsh_image:
    sd      $s0,RBSH_SAVED($a0)
    sd      $s1,RBSH_SAVED+8($a0)
    sd      $s2,RBSH_SAVED+16($a0)
    sd      $s3,RBSH_SAVED+24($a0)
    sd      $s4,RBSH_SAVED+32($a0)
    sd      $s5,RBSH_SAVED+40($a0)
    sd      $s6,RBSH_SAVED+48($a0)
    sd      $s7,RBSH_SAVED+56($a0)
    sd      $fp,RBSH_SAVED+64($a0)
    sd      $gp,RBSH_SAVED+72($a0)
    li      $t0,RBSH_CODE
    addiu   $t1,$t0,RBSH_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    lw      $s0,RBSH_PLAN($a0)
    lw      $s1,RBSH_PLAN+4($a0)
    lw      $s2,RBSH_PLAN+8($a0)
    lw      $s3,RBSH_PLAN+12($a0)
    lw      $s4,RBSH_PLAN+16($a0)
    lw      $s5,RBSH_PLAN+20($a0)
    lw      $gp,RBSH_PLAN+24($a0)
    lw      $fp,RBSH_PLAN+28($a0)
    lui     $s6,0xa470
    ori     $s6,$s6,0x10
    lui     $s7,0xa404
    ori     $s7,$s7,0x18
    lui     $a1,1
    mfc0    $t1,$9
    move    $a2,$t1
    lw      $a3,0($s6)
1:  mfc0    $t2,$9
    lw      $v0,0($s6)
    mfc0    $v1,$9
    xor     $t0,$a3,$v0
    and     $t0,$t0,$a1
    beqz    $t0,2f
     and    $t0,$v0,$a1
    beq     $t0,$gp,3f
     nop
2:  move    $a3,$v0
    subu    $t0,$v1,$t1
    sltiu   $t0,$t0,RBSH_EDGE_LIMIT
    bnez    $t0,1b
     move   $a2,$t2
    b       .Lreturn
     move   $v0,$zero

3:  /* Observe the selected BANK edge, wait past its start, and reopen
       the target from an independently addressed row. NEC uPD488170L
       §§8.2.1–2 distinguish row replacement from refresh restoration. */
    rbsh_wait $v1,RBSH_SETTLE_AGE
    lw      $t0,0($s2)
    lw      $t0,0($s3)
    sync
    mfc0    $s2,$9
    lw      $s3,0($s6)
    lw      $t0,12($s6)
    mfc0    $t1,$9

    rbsh_wait $v1,RBSH_FIRST_AGE
    mfc0    $t2,$9
rbsh_first:
    nop                         /* LW or SW at 0(s0), or same-slot NOP. */
    rbsh_complete $t2,$t3,$t4,$s0

    rbsh_wait $v1,RBSH_MIDDLE_AGE
    mfc0    $s0,$9
    lw      $t5,0($s6)
    lw      $t6,12($s6)
    mfc0    $t7,$9
    bnez    $fp,.Ledge
     nop

    rbsh_wait $v1,RBSH_SECOND_AGE
    mfc0    $t8,$9
rbsh_second:
    nop                         /* LW or SW at 0(s1), or same-slot NOP. */
    rbsh_complete $t8,$t9,$gp,$s1
    rbsh_wait $v1,RBSH_CLOSE_AGE
    b       .Lafter
     move   $fp,$zero

.Ledge:
    /* The second record is an edge bracket in this visitor.
       There is no successor memory or SP request. */
    move    $s5,$t5
    move    $t8,$s0
    move    $fp,$zero
1:  mfc0    $s1,$9
    lw      $t9,0($s6)
    mfc0    $gp,$9
    subu    $k0,$gp,$t8
    sltu    $k1,$fp,$k0
    beqz    $k1,3f
     xor    $k1,$s5,$t9
    move    $fp,$k0
3:  and     $k0,$k1,$a1
    bnez    $k0,2f
     subu   $k0,$gp,$v1
    sltiu   $k0,$k0,RBSH_EDGE_LIMIT
    bnez    $k0,1b
     move   $t8,$s1
    b       .Lreturn
     addiu  $v0,$zero,3
2:  rbsh_wait $gp,RBSH_SETTLE_AGE
.Lafter:
    mfc0    $s1,$9
    lw      $a1,0($s6)
    lw      $s6,12($s6)
    mfc0    $s7,$9

    sw      $a2,RBSH_EDGE($a0)
    sw      $a3,RBSH_EDGE+4($a0)
    sw      $v0,RBSH_EDGE+8($a0)
    sw      $v1,RBSH_EDGE+12($a0)
    sw      $s2,RBSH_BEFORE($a0)
    sw      $s3,RBSH_BEFORE+4($a0)
    sw      $t0,RBSH_BEFORE+8($a0)
    sw      $t1,RBSH_BEFORE+12($a0)
    sw      $t2,RBSH_FIRST($a0)
    sw      $t3,RBSH_FIRST+4($a0)
    sw      $t4,RBSH_FIRST+8($a0)
    sw      $s4,RBSH_FIRST+12($a0)
    sw      $s0,RBSH_BETWEEN($a0)
    sw      $t5,RBSH_BETWEEN+4($a0)
    sw      $t6,RBSH_BETWEEN+8($a0)
    sw      $t7,RBSH_BETWEEN+12($a0)
    sw      $t8,RBSH_SECOND($a0)
    sw      $t9,RBSH_SECOND+4($a0)
    sw      $gp,RBSH_SECOND+8($a0)
    sw      $s5,RBSH_SECOND+12($a0)
    sw      $s1,RBSH_AFTER($a0)
    sw      $a1,RBSH_AFTER+4($a0)
    sw      $s6,RBSH_AFTER+8($a0)
    sw      $s7,RBSH_AFTER+12($a0)
    sw      $fp,RBSH_EDGE_POLL_MAX($a0)
    b       .Lreturn
     addiu  $v0,$zero,1
.Lbusy_timeout:
    addiu   $v0,$zero,2
.Lreturn:
    ld      $s0,RBSH_SAVED($a0)
    ld      $s1,RBSH_SAVED+8($a0)
    ld      $s2,RBSH_SAVED+16($a0)
    ld      $s3,RBSH_SAVED+24($a0)
    ld      $s4,RBSH_SAVED+32($a0)
    ld      $s5,RBSH_SAVED+40($a0)
    ld      $s6,RBSH_SAVED+48($a0)
    ld      $s7,RBSH_SAVED+56($a0)
    ld      $fp,RBSH_SAVED+64($a0)
    jr      $ra
     ld     $gp,RBSH_SAVED+72($a0)
    .org rbsh_image+RBSH_CODE_BYTES
rbsh_end:
    .set pop

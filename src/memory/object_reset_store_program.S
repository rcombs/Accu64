#include "object_reset_store_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.object_reset_store_image,"a",@progbits
    .balign 32
    .globl oms_image, oms_body
oms_image:
    /* a0 = target, a1 = prepared base, a2 = uncached work area,
       a3 = record count. The timed path uses no stack or trace writes. */
    sd      $s0,OMS_SAVED_REGS($a2)
    sd      $s1,OMS_SAVED_REGS+8($a2)
    sd      $s2,OMS_SAVED_REGS+16($a2)
    sd      $s3,OMS_SAVED_REGS+24($a2)
    sd      $s4,OMS_SAVED_REGS+32($a2)
    sd      $s5,OMS_SAVED_REGS+40($a2)
    sd      $s6,OMS_SAVED_REGS+48($a2)
    sd      $s7,OMS_SAVED_REGS+56($a2)
    move    $s7,$ra
    move    $s0,$a0
    move    $s1,$a2
    move    $s2,$a1
    move    $s3,$a3
    mfc0    $t1,$28
    mfc0    $t2,$29
    sw      $t1,OMS_SAVED_TAG($s1)
    sw      $t2,OMS_SAVED_TAG+4($s1)
    sw      $sp,OMS_STACK($s1)
    lw      $t1,0($sp)
    li      $t0,OMS_CODE
    addiu   $t1,$t0,OMS_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* Cache indices repeat after 8 KiB. The selected windows in this
       stride fit disjoint indices, even where the addresses wrap. */
    lw      $s4,OMS_LINE_MASK($s1)
    lw      $t9,OMS_DIRTY($s1)
    li      $t8,OMS_DIRTY_VALUE
    move    $t1,$s2
    move    $t5,$s3
2:  move    $t0,$t1
    addiu   $t2,$t1,OMS_LINES*16
    move    $t3,$s4
3:  andi    $t4,$t3,1
    beqz    $t4,4f
     srl    $t3,$t3,1
    cache   0x01,0($t0)
    lw      $t6,0($t0)
    beqz    $t9,4f
     nop
    sw      $t8,12($t0)
4:  addiu   $t0,$t0,16
    bne     $t0,$t2,3b
     nop
    addiu   $t5,$t5,-1
    bnez    $t5,2b
     addiu  $t1,$t1,OMS_RECORD_BYTES
    sync
    addiu   $a2,$s1,OMS_PRE
    bal     .Ltags
     nop
    li      $s6,OMS_VICTIM+0x20000000
    lw      $t1,12($s6)
    addiu   $t0,$s3,-1
    sll     $t2,$t0,9
    sll     $t3,$t0,6
    sll     $t4,$t0,5
    addu    $t2,$t2,$t3
    addu    $t2,$t2,$t4
    addu    $s4,$s6,$t2
    lw      $t2,12($s4)
    sw      $t1,OMS_OLD_VICTIM($s1)
    sw      $t2,OMS_OLD_VICTIM+4($s1)
    lw      $t0,OMS_LAST_LINE($s1)
    addu    $s2,$s4,$t0
    li      $t0,OMS_TARGET+0x20000000
    lw      $t1,0x84($t0)
    sw      $t1,OMS_PRIME($s1)

    /* Match a late horizontal opening on a fixed passing half-line.
       Take register and bus witnesses outside the stamped train. */
    lui     $s5,0xa440
    lui     $t1,0xa470
    lw      $t2,16($t1)
    sw      $t2,OMS_RI($s1)
    lw      $a3,OMS_PHASE($s1)
    li      $v0,OMS_STORE_VALUE
    mtc1    $v0,$f4
    sync
    mfc0    $t6,$9
    lw      $t0,16($s5)
    lui     $t5,0x0010
    addu    $t5,$t5,$t6
5:  mfc0    $t1,$9
    lw      $t4,16($s5)
    mfc0    $t3,$9
    xori    $t2,$t0,OMS_LINE-2
    xori    $t7,$t4,OMS_LINE
    or      $t2,$t2,$t7
    bnez    $t2,6f
     subu   $t8,$t3,$t5
    sw      $t6,OMS_EDGE($s1)
    sw      $t3,OMS_EDGE+4($s1)
    sw      $t4,OMS_BEAM($s1)
    b       7f
     move   $t5,$t3
6:  bgez    $t8,.Lfailure
     move   $t0,$t4
    b       5b
     move   $t6,$t1
7:  move    $a0,$s0
    move    $a1,$s3
    li      $t9,OMS_CODE+OMS_PAD+20
    mfc0    $t6,$9
8:  subu    $t6,$t6,$t5
    sltiu   $t6,$t6,OMS_AGE
    bnez    $t6,8b
     mfc0   $t6,$9
    accu_count_phase_jump

.Lreport:
    sw      $t0,OMS_STAMP($s1)
    sw      $t1,OMS_STAMP+4($s1)
    sw      $t2,OMS_STAMP+8($s1)
    sw      $t6,OMS_STAMP+12($s1)
    sw      $t7,OMS_STAMP+16($s1)
    sw      $t8,OMS_STAMP+20($s1)
    sw      $t3,OMS_FIRST($s1)
    sw      $t4,OMS_LAST_OPEN($s1)
    sw      $t5,OMS_LAST_CLOSE($s1)
    sw      $t9,OMS_ORDERED($s1)
    sw      $v1,OMS_DRAIN_CLOSE($s1)
    sw      $v0,OMS_DRAIN_WORD($s1)
    lw      $t0,16($s5)
    lui     $t1,0xa470
    lw      $t1,16($t1)
    sw      $t0,OMS_BEAM+4($s1)
    sw      $t1,OMS_RI+4($s1)
    lw      $t0,12($s6)
    lw      $t1,12($s4)
    sw      $t0,OMS_NEW_VICTIM($s1)
    sw      $t1,OMS_NEW_VICTIM+4($s1)
    /* Last record's address is the loop exit pointer minus one stride. */
    lw      $t0,OMS_FIRST_OFFSET($s1)
    lui     $t1,0x2000
    addu    $t0,$t0,$t1
    addu    $t1,$t0,$s0
    lw      $t1,0($t1)
    addu    $t2,$t0,$a0
    lw      $t2,-OMS_RECORD_BYTES($t2)
    sw      $t1,OMS_OLD_TARGET($s1)
    sw      $t2,OMS_OLD_TARGET+4($s1)
    addiu   $a2,$s1,OMS_POST
    bal     .Ltags
     nop
    b       .Lreturn
     move   $v0,$zero
.Lfailure:
    ori     $v0,$zero,1
.Lreturn:
    lw      $t0,OMS_SAVED_TAG($s1)
    lw      $t1,OMS_SAVED_TAG+4($s1)
    mtc0    $t0,$28
    mtc0    $t1,$29
    move    $ra,$s7
    move    $a2,$s1
    ld      $s0,OMS_SAVED_REGS($a2)
    ld      $s1,OMS_SAVED_REGS+8($a2)
    ld      $s2,OMS_SAVED_REGS+16($a2)
    ld      $s3,OMS_SAVED_REGS+24($a2)
    ld      $s4,OMS_SAVED_REGS+32($a2)
    ld      $s5,OMS_SAVED_REGS+40($a2)
    ld      $s6,OMS_SAVED_REGS+48($a2)
    ld      $s7,OMS_SAVED_REGS+56($a2)
    jr      $ra
     nop

.Ltags:
    move    $t0,$s0
    move    $t5,$s3
9:  addiu   $t1,$t0,OMS_LINES*16
10: cache   0x05,0($t0)
    addiu   $t0,$t0,16
    addiu   $a2,$a2,4
    mfc0    $t2,$28
    nop
    bne     $t0,$t1,10b
     sw     $t2,-4($a2)
    addiu   $t5,$t5,-1
    bnez    $t5,9b
     addiu  $t0,$t0,OMS_RECORD_BYTES-OMS_LINES*16
    jr      $ra
     nop

    .org oms_image+OMS_PAD
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
    .org oms_image+OMS_OPEN
.Lopen:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    nop
oms_body:
    nop                         /* 1, first installed store */
    mfc0    $t3,$9               /* 2, final record's first successor */
    .org oms_body+4*109
    mfc0    $t4,$9               /* 110, before the last store at 111 */
    nop
    mfc0    $t5,$9               /* 112, last store successor */
    .org oms_body+4*(OMS_WORDS-3)
    addiu   $a1,$a1,-1
    bnez    $a1,oms_body
     addiu  $a0,$a0,OMS_RECORD_BYTES
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $t9,$9
    nop
    nop
    /* The dependent instruction holds the closing stamp until the last
       victim's backing word has returned through its uncached alias. */
    lw      $v0,12($s2)
    or      $v0,$v0,$zero
    mfc0    $v1,$9
    b       .Lreport
     nop
    .org oms_image+OMS_CODE_BYTES
    .set pop

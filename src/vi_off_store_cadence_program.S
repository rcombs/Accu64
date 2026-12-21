#include "vi_off_store_cadence_layout.h"

    .macro vsc_bank_edge edge
\edge:
    mfc0    $t4,$9
    lw      $t3,0($s1)
    mfc0    $t2,$9
    xor     $t5,$t1,$t3
    and     $t5,$t5,$t6
    beqz    $t5,10f
     and    $t8,$t3,$t6
    beq     $t8,$a3,11f
     nop
10: subu    $t5,$t2,$t7
    move    $t0,$t4
    bltz    $t5,\edge
     move   $t1,$t3
    jr      $ra
     move   $v0,$zero
11: jr      $ra
     ori    $v0,$zero,1
    .endm

    .set push
    .set noreorder
    .set noat
    .section .rodata.vi_off_store_cadence,"a",@progbits
    .balign 32
    .globl accu_vsc_runner, accu_vsc_runner_end

accu_vsc_runner:
    /* a0 uncached trace, a1 lines, a2 Count after rising BANK, a3 dirty. */
    daddiu  $sp,$sp,-96
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,72($sp)
    sw      $t1,76($sp)
    move    $s0,$a0
    li      $s1,0xa4700010
    li      $s2,VSC_DATA
    sll     $s3,$a1,4
    addu    $s3,$s3,$s2
    li      $s4,VSC_PAIR_EVEN
    li      $s5,VSC_PAIR_ODD
    ori     $s6,$zero,VSC_PAIR_STEP
    move    $s7,$a2

    /* Flush all indices, including the saved caller frame. The image
       never accesses the frame again until the test lines are flushed. */
    li      $t0,VSC_ALIAS
1:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$s2,1b
     nop
    li      $t0,VSC_ALIAS
    beqz    $a3,.Lpre_tags
     nop
    li      $t1,VSC_VICTIM
2:  xor     $t2,$t1,$t0
    sw      $t2,0($t0)
    xori    $t2,$t2,4
    sw      $t2,4($t0)
    xori    $t2,$t2,12
    sw      $t2,8($t0)
    xori    $t2,$t2,4
    sw      $t2,12($t0)
    addiu   $t0,$t0,16
    bne     $t0,$s2,2b
     nop

.Lpre_tags:
    li      $t0,VSC_ALIAS
    li      $t1,0x0fffffc0
    li      $t2,0x1ffff000
    move    $t3,$zero
3:  cache   0x05,0($t0)
    and     $t4,$t0,$t2
    srl     $t4,$t4,4
    ori     $t4,$t4,0xc0
    mfc0    $t5,$28
    and     $t5,$t5,$t1
    bnez    $a3,4f
     nop
    andi    $t5,$t5,0xc0
    move    $t4,$zero
4:  xor     $t5,$t5,$t4
    sltu    $t5,$zero,$t5
    addu    $t3,$t3,$t5
    addiu   $t0,$t0,16
    bne     $t0,$s2,3b
     nop
    sw      $t3,VSC_PRE_ERRORS($s0)

    li      $t0,VSC_RUNNER
    addiu   $t1,$t0,accu_vsc_runner_end-accu_vsc_runner
5:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,5b
     nop

    /* A falling edge supplies a neighbouring period witness. Keep the
       rising bracket in registers through issue and the closing RI read. */
    lui     $t6,1
    mfc0    $t0,$9
    lw      $t1,0($s1)
    addiu   $t7,$t0,16000
    bal     .Ledge
     move   $a3,$zero
    beqz    $v0,.Lunanchored
     nop
    sw      $t0,VSC_FALL+0($s0)
    sw      $t2,VSC_FALL+4($s0)
    sw      $t3,VSC_FALL+8($s0)
    move    $t0,$t4
    move    $t1,$t3
    bal     .Ledge
     move   $a3,$t6
    bnez    $v0,.Lgate
     nop
.Lunanchored:
    /* Retain the stream and payload if BANK is absent. The ROM reports
       a failed phase witness for every such unanchored observation. */
    move    $t0,$zero
    move    $t1,$zero
    move    $t3,$zero
    mfc0    $t2,$9
.Lgate:
    addu    $a0,$t2,$s7
6:  mfc0    $t5,$9
    subu    $t5,$t5,$a0
    bltz    $t5,6b
     nop
    b       .Lissue
     move   $t4,$s2

    .org accu_vsc_runner+VSC_ISSUE_OFF
.Lissue:
    /* VR4300 User's Manual §§4.6.6–7 and 11.3.2. Each 16-byte
       line allocates on its first SW. Only the state of its victim
       can change the first 512 allocations between the two arms. */
    mfc0    $t8,$9
.Lstores:
    sw      $s4,0($t4)
    sw      $s5,4($t4)
    addiu   $t4,$t4,8
    bne     $t4,$s3,.Lstores
     addu   $s4,$s4,$s6
    mfc0    $t9,$9
    sync
    mfc0    $v1,$9
    lw      $t7,0($s1)
    mfc0    $t6,$9
    li      $a1,VSC_ALIAS | 0x20000000
    lw      $a2,0($a1)
    or      $a2,$a2,$zero
    mfc0    $a3,$9

    sw      $t0,VSC_RISE+0($s0)
    sw      $t2,VSC_RISE+4($s0)
    sw      $t3,VSC_RISE+8($s0)
    sw      $t1,VSC_PREV_RI($s0)
    sw      $a0,VSC_GATE($s0)
    sw      $t8,VSC_OPEN($s0)
    sw      $t9,VSC_ISSUED($s0)
    sw      $v1,VSC_SYNC($s0)
    sw      $t7,VSC_POST_RI($s0)
    sw      $t6,VSC_POST_HI($s0)
    sw      $a3,VSC_WITNESS($s0)
    sw      $a2,VSC_FIRST_VICTIM($s0)
    sw      $v0,VSC_ANCHORED($s0)

    /* The first uncached witness precedes the trace writes. Check the
       first unreplaced index too, or the last index when all were
       replaced. Both reads precede the explicit writebacks. */
    subu    $t3,$s3,$s2
    sltiu   $t2,$t3,VSC_DCACHE
    bnez    $t2,7f
     nop
    ori     $t3,$zero,VSC_DCACHE-16
7:  addu    $t0,$a1,$t3
    lw      $t1,0($t0)
    sw      $t1,VSC_NEXT_VICTIM($s0)
    li      $t0,VSC_DATA-VSC_DCACHE
8:  addiu   $t0,$t0,VSC_DCACHE
    addiu   $t1,$t0,VSC_DCACHE
    sltu    $t1,$t1,$s3
    bnez    $t1,8b
     nop
    cache   0x05,0($t0)
    addiu   $t1,$s3,-16
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,VSC_FIRST_TAG($s0)
    cache   0x05,0($t1)
    nop
    nop
    nop
    mfc0    $t2,$28
    sw      $t2,VSC_LAST_TAG($s0)

    li      $t0,VSC_ALIAS
9:  cache   0x01,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$s2,9b
     nop
    /* The uncached read follows the explicit writebacks. The caller
       reads the complete destination and alias payload after return. */
    lw      $t0,0($s1)
    lw      $t0,72($sp)
    lw      $t1,76($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,96

    vsc_bank_edge .Ledge
    .balign 32
accu_vsc_runner_end:
    .set pop

#include "vi_off_victim_banks_program.inc"

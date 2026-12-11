#include "rdram_fixtures.h"
#include "rdp_fetch_program.h"

    .set noreorder
    .set nomacro
    .section .rodata.accu64.after_timing.rdp_fetch_opening,"a",@progbits
    .balign 32
    .globl accu_rdp_fetch_opening
    .type accu_rdp_fetch_opening,@object
accu_rdp_fetch_opening:
    /* a0: Count epoch, a1: relative END target, a2: END, a3: output.
       This leaf uses only its own lines from prefill through the last sample. */
    move    $v1,$ra
    bal     1f
     nop
1:  addiu   $t0,$ra,.Ltimed-1b
    addiu   $t1,$ra,.Lwarm_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t0,0xa410
    lui     $t1,0xa430
    /* Fill the output D-cache lines before END, leaving the timed
       samples free of write-allocate misses. */
    lw      $zero,0($a3)
    lw      $zero,16($a3)
    lw      $zero,32($a3)
    lw      $zero,48($a3)
    lw      $zero,64($a3)
    lw      $zero,80($a3)
    lw      $zero,96($a3)
    lw      $zero,112($a3)
    b       .Ltimed
     nop

    .macro wait_deadline
.Lwait\@:
    mfc0    $t2,$9
    subu    $t3,$t2,$a0
    sltu    $t4,$t3,$a1
    bnez    $t4,.Lwait\@
     nop
    .endm

    .macro sample offset, before=0
    mfc0    $t2,$9
    .if \before
    lw      $t9,4($t0)          /* DPC_END before publication */
    .endif
    lw      $t7,8($t0)          /* DPC_CURRENT */
    mfc0    $t8,$9
    .if !\before
    lw      $t9,4($t0)          /* DPC_END */
    .endif
    lw      $v0,12($t0)         /* DPC_STATUS */
    lw      $t3,8($t1)          /* MI_INTR */
    mfc0    $t4,$9
    subu    $t2,$t2,$a0
    subu    $t8,$t8,$a0
    subu    $t4,$t4,$a0
    sw      $t2,\offset+0($a3)
    sw      $t4,\offset+4($a3)
    sw      $t9,\offset+8($a3)
    sw      $t7,\offset+12($a3)
    sw      $v0,\offset+16($a3)
    sw      $t3,\offset+20($a3)
    sw      $t8,\offset+24($a3)
    .endm

    .balign 32
.Ltimed:
    addiu   $a1,$a1,-RDP_FETCH_PRE_OFFER
    wait_deadline
    sample  RDP_FETCH_FIRST_STAMP,1
    addiu   $a1,$a1,RDP_FETCH_PRE_OFFER
    wait_deadline
    mfc0    $t5,$9
    sw      $a2,4($t0)
    sync
    mfc0    $t6,$9
    sample  RDP_FETCH_FIRST_STAMP + RDP_FETCH_STAMP_BYTES
    subu    $t5,$t5,$a0
    subu    $t6,$t6,$a0
    sw      $t5,0($a3)
    sw      $t6,4($a3)

    addiu   $a2,$zero,RDP_FETCH_OPENING_SAMPLES
    addiu   $a1,$t5,RDP_FETCH_OPENING_STEP
.Lopening:
    wait_deadline
    sample  RDP_FETCH_FIRST_STAMP + 2 * RDP_FETCH_STAMP_BYTES
    addiu   $a2,$a2,-1
    addiu   $a1,$a1,RDP_FETCH_OPENING_STEP
    bnez    $a2,.Lopening
     addiu  $a3,$a3,RDP_FETCH_STAMP_BYTES

    jr      $v1
     move   $ra,$v1
    .balign 32
.Lwarm_end:
    .org accu_rdp_fetch_opening + ACCU_MATCHED_FETCH_CODE_BYTES
    .size accu_rdp_fetch_opening,.-accu_rdp_fetch_opening

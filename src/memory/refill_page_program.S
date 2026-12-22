/* A 64-line read-only sweep. Timed code and priming are shared across the
 * four address layouts and both cache states. No table or stack loads
 * can touch D-cache between preparation and the measured stream. */
#include "rdram/sru_refresh_poll.inc"
    .set noreorder
    .section .text.accu_refill_page,"ax",@progbits

    .macro page name, fp, bank=0
    .balign 32
    .global \name
    .ent \name
\name:
    move     $t0,$a0
    li       $t5,64
1:  cache    0x01,0($t0)       /* Clear dirty aliases as well as target tags. */
    addiu    $t5,$t5,-1
    bnez     $t5,1b
     addiu   $t0,$t0,16
    sync
    andi     $t0,$a1,0x100
    beqz     $t0,3f
     move    $t0,$a0
    li       $t5,64
2:  lw       $t1,0($t0)
    addiu    $t5,$t5,-1
    bnez     $t5,2b
     addiu   $t0,$t0,16
3:  la       $t0,.Lgate\@
    la       $t1,.Lreturn\@+4
6:  cache    0x14,0($t0)
    addiu    $t0,$t0,32
    sltu     $t6,$t1,$t0
    beqz     $t6,6b
     nop
    .balign 32
.Lgate\@:
    andi     $t0,$a1,0x200
    bnez     $t0,.Lquiet\@
     nop
    sru_refresh_poll
    bnez     $v1,.Lprime\@
     move    $t9,$v0
    li       $t0,2
    jr       $ra
     sw      $t0,16($a3)
.Lquiet\@:
    lui      $t0,0xa440
    mfc0     $t9,$9
    lw       $t1,0x10($t0)
    andi     $t1,$t1,0x3fe
    li       $t5,4096
4:  mfc0     $t4,$9
    lw       $t6,0x10($t0)
    andi     $t6,$t6,0x3fe
    bne      $t6,$t1,5f
     addiu   $t5,$t5,-1
    bnez     $t5,4b
     move    $t9,$t4
    sw       $zero,0($t0)
    sync
    li       $t0,1             /* VI line timeout. Elapsed is absent. */
    jr       $ra
     sw      $t0,16($a3)
5:  mfc0     $t7,$9
    sw       $zero,0($t0)      /* Stop VI after alignment. */
    sync
.Lprime\@:
    lw       $t8,0($a2)        /* Common uncached prime in a third page. */
    lw       $t8,4($a2)
    move     $t6,$t7
8:  mfc0     $t4,$9
    subu     $t4,$t4,$t6
    sltiu    $t4,$t4,192
    bnez     $t4,8b
     nop
    andi     $a1,$a1,1
    li       $t7,6
    subu     $t7,$t7,$a1
    move     $t3,$zero
    li       $t2,0x811c9dc5
    li       $t5,64
    b        .Lstart\@
     nop
    .balign 32
.Lstart\@:
    mfc0     $v0,$9
    nop
    nop
    nop
7:  srlv     $t0,$t3,$a1
    sllv     $t1,$t3,$t7
    or       $t0,$t0,$t1
    andi     $t0,$t0,63
    sll      $t0,$t0,4
    addu     $t0,$t0,$a0
    .if \fp
    lwc1     $f8,0($t0)
    .else
    lw       $t1,0($t0)
    .endif
    addiu    $t3,$t3,1
    addiu    $t5,$t5,-1
    sll      $t4,$t2,5
    addu     $t2,$t4,$t2
    nop
    nop
    .if \fp
    mfc1     $t1,$f8
    .else
    nop
    .endif
    nop
    nop
    bnez     $t5,7b
     xor     $t2,$t2,$t1
    sync
    mfc0     $v1,$9
    nop
    nop
    subu     $v1,$v1,$v0
    .if \bank
    /* The Count window is already closed. Sample the raw BANK latch
       before publishing the trace or issuing another RAM request. */
    lui      $t0,0xa470
    mfc0     $t3,$9
    lw       $t4,16($t0)
    mfc0     $t5,$9
    sw       $t3,32($a3)
    sw       $t5,36($a3)
    sw       $t4,40($a3)
    .endif
    sw       $t2,4($a3)
    sw       $t1,8($a3)
    sw       $t8,12($a3)
    sw       $t9,20($a3)
    sw       $t6,24($a3)
    sw       $v0,28($a3)
.Lreturn\@:
    jr       $ra
     sw      $v1,0($a3)
    .end \name
    .endm

    page accu_page_lw,0
    page accu_page_lwc1,1
    page accu_page_lw_bank,0,1
    page accu_page_lwc1_bank,1,1

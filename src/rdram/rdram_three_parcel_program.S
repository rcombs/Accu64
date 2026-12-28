#include "cpu/count_phase_gate.inc"

    .section .rodata.rdram_three_parcel,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl rtcp_image, rtcp_end, rtcp_open, rtcp_owner, rtcp_release
    .globl rtcp_first, rtcp_second, rtcp_observe

    /* All plan and stack traffic precedes the RDRAM prime and phase
       gate. Keep the live samples in registers until the marker poll
       has completed. The CPU does not read RI on this path. */
rtcp_image:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    lw      $s0,0($a0)                   /* Initial END. */
    lw      $s1,4($a0)                   /* First optional END. */
    lw      $s2,8($a0)                   /* Second optional END. */
    lw      $s3,12($a0)                  /* Optional dependent load. */
    lw      $s4,16($a0)                  /* Load age in Count. */
    lw      $s5,20($a0)                  /* Guarded DPC origin. */
    lw      $a3,24($a0)                  /* Requested release phase. */
    lw      $s6,28($a0)                  /* Last deliberate row access. */
    move    $t0,$a2
    addiu   $t1,$a2,rtcp_end-rtcp_image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    addiu   $t9,$a2,.Lphase_end-rtcp_image
    lw      $a2,0($s6)
    lui     $fp,0xa410
    lui     $a0,0xa404
    accu_count_phase_jump $s5
    .rept 5
    nop
    .endr
.Lphase_end:
    b       rtcp_open
     nop

    .balign 32
rtcp_open:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    ori     $v0,$zero,0x00ad
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
rtcp_owner:
    sw      $s0,4($fp)
    sync
    mfc0    $t4,$9
    mfc0    $t5,$9
rtcp_release:
    sw      $v0,16($a0)
    sync
    mfc0    $t6,$9

    /* The replenishment slots use the original 48/112 Count gates.
       The branch-likely annuls the store in the matched shorter arms. */
    .macro rtcp_gate age
    addiu   $s7,$t2,\age
1:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s7
    bltz    $v0,1b
     nop
    .endm
    rtcp_gate 48
    mfc0    $t7,$9
    bnezl   $s1,2f
rtcp_first:
     sw     $s1,4($fp)
2:  sync
    mfc0    $t8,$9
    rtcp_gate 112
    mfc0    $t9,$9
    bnezl   $s2,3f
rtcp_second:
     sw     $s2,4($fp)
3:  sync
    mfc0    $gp,$9

    /* A single independently scheduled demand or its annulled slot.
       The dependent use closes the reply. Only Cause is polled for
       the RSP's marker, including in the uninstrumented cuts. */
    addu    $s7,$t2,$s4
4:  mfc0    $v0,$9
    nop
    subu    $v0,$v0,$s7
    bltz    $v0,4b
     move   $v1,$zero
    mfc0    $s5,$9
    bnezl   $s3,5f
rtcp_observe:
     lw     $v1,0($s3)
5:  or      $s4,$v1,$zero
    mfc0    $s6,$9
    move    $k0,$zero
    move    $k1,$zero
    move    $a3,$zero
6:  mfc0    $v0,$9
    mfc0    $v1,$13
    andi    $v1,$v1,0x400
    bnez    $v1,7f
     subu   $s7,$v0,$t2
    sltiu   $v1,$s7,4096
    move    $k0,$v0
    bnez    $v1,6b
     ori    $a3,$a3,2
    b       8f
     nop
7:  mfc0    $k1,$9
    ori     $a3,$a3,1
8:  sw      $t0,0($a1)
    sw      $t1,4($a1)
    sw      $t2,8($a1)
    sw      $t3,12($a1)
    sw      $t4,16($a1)
    sw      $t5,20($a1)
    sw      $t6,24($a1)
    sw      $t7,28($a1)
    sw      $t8,32($a1)
    sw      $t9,36($a1)
    sw      $gp,40($a1)
    sw      $s5,44($a1)
    sw      $s6,48($a1)
    sw      $k0,52($a1)
    sw      $k1,56($a1)
    sw      $s4,60($a1)
    sw      $a2,64($a1)
    sw      $a3,68($a1)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
rtcp_end:
    .set pop

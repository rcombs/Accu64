#include "pi_rom_sp_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.pi_rom_sp_cpu,"a",@progbits
    .balign 32
    .globl prs_image,prs_end,prs_access
prs_image:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    addiu   $t0,$a1,prs_end-prs_image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop

    /* All live data stays in registers from BANK alignment through
       the last Cause stamp. No SP, PI or RI reads overlap the LW. */
    lui     $t7,0xa470
    lui     $t8,1
    mfc0    $t9,$9
    lw      $s2,16($t7)
    move    $s0,$t9
2:  mfc0    $t0,$9
    lw      $s3,16($t7)
    mfc0    $s1,$9
    xor     $t1,$s2,$s3
    and     $t1,$t1,$s3
    and     $t1,$t1,$t8
    bnez    $t1,3f
     subu   $t1,$s1,$t9
    move    $s0,$t0
    sltiu   $t1,$t1,28000
    bnez    $t1,2b
     move   $s2,$s3
    move    $s3,$zero
3:  addu    $t1,$s1,$a3
    addiu   $t1,$t1,2          /* Keep release off the early edge of its launch band. */
    lui     $t7,0xa404
    andi    $s7,$a2,9
    andi    $t8,$s7,1
    addiu   $t9,$a1,.Lcpu_runway-prs_end
    andi    $v1,$a2,16
    srl     $v1,$v1,1
    xori    $v1,$v1,8
    addu    $t9,$t9,$v1
4:  mfc0    $s4,$9
    subu    $t0,$s4,$t1
    bltz    $t0,4b
     nop
    sw      $t8,16($t7)        /* Zero leaves the parked SP halted. */
    mfc0    $s5,$9
    andi    $t8,$a2,2
    andi    $t7,$a2,4
    lui     $a1,0xb000
    move    $v0,$zero
    /* The two entry bases select 503 or 505 scalar instructions.
       The release-to-opening path has no Count polling loop. */
    jr      $t9
     nop
.Lcpu_runway:
    .rept PRS_CPU_RUNWAY
    addu    $zero,$zero,$zero
    .endr
    mfc0    $s6,$9
    mfc0    $a3,$13
    nop
    mfc0    $t4,$9
    bnezl   $t8,8f
prs_access:
     lw     $v0,0($a1)
    bnez    $t7,8f
     nop
    .rept PRS_SHAM_SLOTS
    addu    $v0,$v0,$zero
    .endr
8:  xor     $v0,$v0,$zero
    mfc0    $t5,$9
    mfc0    $a2,$13
    nop
    mfc0    $t6,$9

    andi    $t7,$s7,8
    move    $t8,$zero
    beqz    $t7,12f
     move   $t9,$zero
    lui     $t0,0xa404
    mfc0    $t7,$9
    lw      $t8,24($t0)
    mfc0    $t9,$9
12:

    /* BREAK asserts a sticky SP interrupt. Poll only CP0 Cause
       after closing the access window. */
    move    $t2,$s6
    move    $t3,$t6
    beqz    $s7,11f
     andi   $t0,$a3,0x400
    beqz    $t0,10f
     move   $t2,$s4
    b       11f
     move   $t3,$t4
10:
    andi    $t0,$a2,0x400
    bnez    $t0,11f
     move   $t2,$s6
    move    $t2,$t5
9:  mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t3,$9
    andi    $t1,$t1,0x400
    bnez    $t1,11f
     nop
    subu    $t1,$t3,$s4
    sltiu   $t1,$t1,4096
    bnez    $t1,9b
     move   $t2,$t0
    move    $t3,$zero
11: sw      $s0,PRS_EDGE_LO($a0)
    sw      $s1,PRS_EDGE_HI($a0)
    sw      $s2,PRS_RI_LO($a0)
    sw      $s3,PRS_RI_HI($a0)
    sw      $s4,PRS_RELEASE_LO($a0)
    sw      $s5,PRS_RELEASE_HI($a0)
    sw      $t4,PRS_ACCESS_LO($a0)
    sw      $t5,PRS_ACCESS_HI($a0)
    sw      $v0,PRS_VALUE($a0)
    sw      $a3,PRS_CAUSE_BEFORE($a0)
    sw      $a2,PRS_CAUSE_AFTER($a0)
    sw      $t2,PRS_IRQ_LO($a0)
    sw      $t3,PRS_IRQ_HI($a0)
    sw      $s6,PRS_PRE_CAUSE_LO($a0)
    sw      $t6,PRS_POST_CAUSE_HI($a0)
    sw      $t7,PRS_BUSY_LO($a0)
    sw      $t9,PRS_BUSY_HI($a0)
    sw      $t8,PRS_BUSY($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
prs_end:

    .section .rodata.pi_rom_sp_rsp,"a",@progbits
    .balign 8
    .globl prs_rsp,prs_length,prs_delay,prs_runway,prs_offer,prs_marker_jump,prs_marker,prs_rsp_end
prs_rsp:
    .irp r,8,9,10,11,12
    sw      $\r,PRS_RSP_SAVE+4*(\r-8)($zero)
    .endr
prs_length:
    ori     $9,$zero,0
    ori     $11,$zero,PRS_POLL_LIMIT
    move    $12,$zero
prs_delay:
    ori     $8,$zero,0
    jr      $8
     nop
prs_runway:
    .rept PRS_RSP_RUNWAY
    addu    $zero,$zero,$zero
    .endr
prs_offer:
    mtc0    $9,$2               /* Patched to WR_LEN for DMEM to RAM. */
prs_marker_jump:
    nop                         /* Patched to jump only in the return cut. */
2:  mfc0    $10,$6
    addiu   $11,$11,-1
    or      $12,$12,$10
    beqz    $10,3f
     nop
    bnez    $11,2b
     nop
3:  sw      $11,PRS_RSP_RESULT($zero)
    sw      $12,PRS_RSP_RESULT+4($zero)
    sw      $10,PRS_RSP_RESULT+8($zero)
    .irp r,8,9,10,11,12
    lw      $\r,PRS_RSP_SAVE+4*(\r-8)($zero)
    .endr
    /* BREAK is at least this many scalar clocks after the clear BUSY
       sample, even when CPU Cause first sees it after the cart load. */
    .rept PRS_IRQ_TAIL
    nop
    .endr
    break   0
     nop
prs_marker:
    ori     $9,$zero,0x10       /* SP_STATUS Set Intr, from RSP COP0. */
    .rept PRS_MARKER_LEAD
    nop
    .endr
    mtc0    $9,$4
    b       2b
     nop
prs_rsp_end:
    .set pop

#include "vi_fetch_priority_layout.h"

#ifdef VFR_IMAGE
#define vfp_start vfr_start
#define vfp_end vfr_end
#define vfp_donor vfr_donor
#define vfp_own vfr_own
#define vfp_follow vfr_follow
#define vfp_cpu vfr_cpu
#define vfp_local vfr_local
#define vfp_status vfr_status
    .section .rodata.vi_fetch_race_image,"a",@progbits
#else
    .section .rodata.vi_fetch_priority_image,"a",@progbits
#endif
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl vfp_start,vfp_end,vfp_donor,vfp_own,vfp_follow,vfp_cpu,vfp_local,vfp_status
vfp_start:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    move    $s6,$a1
    addiu   $t0,$a1,vfp_end-vfp_start
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    move    $t0,$s0
    addiu   $t1,$s0,VFP_CLOCK_BYTES
2:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop
    lui     $s1,0xa440
    lui     $s2,0xa404
    lui     $a3,0xa470
    addiu   $a2,$zero,VFP_OPEN_LINE-4
    mfc0    $s7,$9
    sync

    /* The short vertical window starts after this adjacent CURRENT edge.
       Count runs at half PClock (VR4300 UM §6.3.3). */
    lw      $t2,16($s1)
    mfc0    $t1,$9
3:  mfc0    $t0,$9
    lw      $t3,16($s1)
    andi    $t4,$t2,0x3fe
    subu    $t4,$t4,$a2
    bnez    $t4,4f
     andi   $t5,$t3,0x3fe
    subu    $t5,$t5,$a2
    addiu   $t5,$t5,-2
    beqz    $t5,5f
     nop
4:  move    $t2,$t3
    move    $t1,$t0
    subu    $t4,$t0,$s7
    lui     $t5,0x0021
    sltu    $t4,$t4,$t5
    bnez    $t4,3b
     nop
    b       .Lreturn
     nop
5:  mfc0    $s3,$9
    addiu   $t4,$a2,-(VFP_OPEN_LINE-2)
    beqz    $t4,.Lbeam
     nop
    /* BANK advances on the programmed horizontal cadence. Take a
       separated sample before the next edge, with no RI read near it.
       Repeated RI reads can inhibit the bit transition. */
    addiu   $t6,$s3,2720
6:  mfc0    $t0,$9
    subu    $t4,$t0,$t6
    bltz    $t4,6b
     nop
    lw      $t2,16($a3)
    sw      $t0,VFP_RI_LO($s0)
    sw      $t2,VFP_RI_BEFORE($s0)
    addiu   $a2,$a2,2
    lw      $t2,16($s1)
    b       3b
     mfc0   $t1,$9
.Lbeam:
    sw      $t1,VFP_BEAM_LO($s0)
    sw      $s3,VFP_BEAM_HI($s0)
    sw      $t2,VFP_BEAM_BEFORE($s0)
    sw      $t3,VFP_BEAM_AT($s0)

    /* Close the BANK bracket in the blank lead-in before the armed
       interval. There are no RI reads during the transfer or drain. */
    addiu   $t6,$s3,128
7:
    mfc0    $t0,$9
    subu    $t4,$t0,$t6
    bltz    $t4,7b
     nop
    lw      $t3,16($a3)
    mfc0    $t4,$9
    sw      $t4,VFP_RI_HI($s0)
    sw      $t3,VFP_RI_AT($s0)
    lw      $s5,VFP_COUNT($s0)
    sll     $s5,$s5,5
    addu    $s5,$s5,$s0
    move    $s4,$s0

.Lnext:
    beq     $s4,$s5,.Lstop
     nop
    lw      $t6,VFP_STEP_AGE($s4)
    lw      $t5,VFP_STEP_OP($s4)
    lw      $t2,VFP_STEP_ADDR($s4)
    lw      $t3,VFP_STEP_HI($s4)
    lw      $t4,VFP_STEP_LO($s4)
    addu    $t6,$t6,$s3
8:  mfc0    $t7,$9
    subu    $t7,$t7,$t6
    bltz    $t7,8b
     move   $v0,$zero
    addiu   $t7,$t5,-VFP_DONOR
    beqz    $t7,.Ldonor
     addiu  $t7,$t5,-VFP_INCUMBENT
    beqz    $t7,.Lowner
     addiu  $t7,$t5,-VFP_FOLLOW
    beqz    $t7,.Loffer
     addiu  $t7,$t5,-VFP_CPU
    beqz    $t7,.Lload
     addiu  $t7,$t5,-VFP_LOCAL
    beqz    $t7,.Llocal
     addiu  $t7,$t5,-VFP_STATUS
    beqz    $t7,.Lstatus
     mfc0   $t0,$9
#ifdef VFR_IMAGE
    addiu   $t7,$t5,-VFP_WRITE
    beqz    $t7,.Lwrite
     nop
#endif
    b       .Lsave
     mfc0   $t1,$9
#ifdef VFR_IMAGE
.Lwrite:
    /* RSP Programmer's Guide, DMA Length Registers. MEM_ADDR and
       DRAM_ADDR are preloaded. WR_LEN opens the outgoing descriptor. */
    mfc0    $t0,$9
    .globl vfr_write
vfr_write:
    sw      $t4,12($s2)
    sync
    b       .Lsave
     mfc0   $t1,$9
#endif
.Ldonor:
    dsll32  $t3,$t3,0
    dsll32  $t4,$t4,0
    dsrl32  $t4,$t4,0
    or      $t3,$t3,$t4
    mfc0    $t0,$9
vfp_donor:
    sd      $t3,0($t2)
    sync
    b       .Lsave
     mfc0   $t1,$9
.Lowner:
    mfc0    $t0,$9
vfp_own:
    sw      $t4,8($s2)
    sync
    b       .Lsave
     mfc0   $t1,$9
.Loffer:
    sw      $t3,0($s2)
    sw      $t2,4($s2)
    mfc0    $t0,$9
vfp_follow:
    sw      $t4,8($s2)
    sync
    b       .Lsave
     mfc0   $t1,$9
.Lload:
    mfc0    $t0,$9
vfp_cpu:
    lw      $v0,0($t2)
    xori    $v0,$v0,VFP_XOR
    b       .Lsave
     mfc0   $t1,$9
.Llocal:
    mfc0    $t0,$9
vfp_local:
    lw      $v0,0($t2)
    or      $v0,$v0,$zero
    b       .Lsave
     mfc0   $t1,$9
.Lstatus:
vfp_status:
    lw      $v0,16($s2)
    or      $v0,$v0,$zero
    mfc0    $t1,$9
.Lsave:
    sw      $t0,VFP_STEP_OPEN($s4)
    sw      $t1,VFP_STEP_CLOSE($s4)
    sw      $v0,VFP_STEP_VALUE($s4)
    b       .Lnext
     addiu  $s4,$s4,VFP_STEP_BYTES

.Lstop:
    /* Wait for the blank line without reading device registers across
       any part of the one visible line. Only observe CURRENT at the cut. */
    addiu   $t6,$s3,5900
9:  mfc0    $t0,$9
    subu    $t7,$t0,$t6
    bltz    $t7,9b
     nop
10: mfc0    $t0,$9
    lw      $t2,16($s1)
    andi    $t3,$t2,0x3fe
    addiu   $t3,$t3,-VFP_STOP_AT
    beqz    $t3,11f
     subu   $t4,$t0,$s3
    sltiu   $t4,$t4,8000
    bnez    $t4,10b
     nop
    b       .Lreturn
     nop
11: sw      $zero,0($s1)
    sync
    mfc0    $t1,$9
    sw      $t0,VFP_STOP_LO($s0)
    sw      $t1,VFP_STOP_HI($s0)
    sw      $t2,VFP_STOP_LINE($s0)
    ori     $t2,$zero,1
    sw      $t2,VFP_DONE($s0)
.Lreturn:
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
vfp_end:
    .set pop

#include "vi_kill_we_layout.h"

/* a0: installed code, a1: clock record, a2: uncached probe word,
 * a3: first probe age, or zero for the independent no-memory pass. */
.section .rodata.vi_kill_we_image,"a",@progbits
.balign 32
.set noreorder
.globl vkw_clock_image
vkw_clock_image:
    addiu   $t0,$a0,VKW_CODE_BYTES
1:
    cache   0x14,0($a0)
    addiu   $a0,$a0,32
    bne     $a0,$t0,1b
     nop
    move    $t0,$a1
    addiu   $t1,$a1,VKW_CLOCK_BYTES
2:
    sw      $zero,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,2b
     nop
    sync
    lui     $t0,0xa440
    lui     $t1,0x001c
    mfc0    $t2,$9

    /* Arm while the preceding halfline is visible, then bracket the
     * 158 to 160 edge. Only the second stamp starts the probe schedule.
     * VR4300 User's Manual §6.3.3 defines Count's half-rate clock. */
    ori     $t8,$zero,158
3:
    mfc0    $t3,$9
    lw      $t4,16($t0)
    subu    $t5,$t3,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lfailed
     andi   $t4,$t4,0x3fe
    bne     $t4,$t8,3b
     nop
4:
    move    $t6,$t3
    mfc0    $t3,$9
    lw      $t4,16($t0)
    mfc0    $t7,$9
    subu    $t5,$t7,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lfailed
     andi   $t4,$t4,0x3fe
    beq     $t4,$t8,4b
     nop
    addiu   $t4,$t4,-160
    bnez    $t4,.Lfailed
     sw     $t6,0($a1)
    sw      $t7,4($a1)

    /* The clock record was made dirty and resident before the edge.
     * The loop issues only one uncached word read at each Count gate. */
    beqz    $a3,.Lquiet
     addiu  $t0,$a1,VKW_READS
    addiu   $t8,$t0,VKW_SAMPLE_BYTES*VKW_SAMPLES
.Lsample:
    mfc0    $t2,$9
    subu    $t3,$t2,$t7
    sltu    $t3,$t3,$a3
    bnez    $t3,.Lsample
     nop
    mfc0    $t4,$9
    lw      $t5,0($a2)
    or      $t5,$t5,$zero
    mfc0    $t6,$9
    sw      $t4,0($t0)
    sw      $t6,4($t0)
    sw      $t5,8($t0)
    addiu   $a3,$a3,VKW_CADENCE
    addiu   $t0,$t0,VKW_SAMPLE_BYTES
    bne     $t0,$t8,.Lsample
     nop
.Lquiet:
    mfc0    $t2,$9
    subu    $t3,$t2,$t7
    sltiu   $t3,$t3,8192
    bnez    $t3,.Lquiet
     nop
    lui     $t0,0xa440
    lw      $t4,16($t0)
    mfc0    $t5,$9
    sw      $t4,8($a1)
    sw      $t5,12($a1)
    jr      $ra
     ori    $v0,$zero,1
.Lfailed:
    jr      $ra
     move   $v0,$zero
    .space VKW_CODE_BYTES-(.-vkw_clock_image)

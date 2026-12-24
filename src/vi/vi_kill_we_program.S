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
    ori     $t8,$zero,VKW_COMPARE_AGE
    beq     $a3,$t8,.Lcompare
     nop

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
.Lopen:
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

    /* Only MI.VI is unmasked. The compare on line 160 lets this
     * worker bracket the edge without polling RCP registers. */
.Lcompare:
    mfc0    $t6,$9
    mfc0    $t4,$13
    andi    $t4,$t4,0x400
    bnez    $t4,.Lfailed
     nop
.Lcompare_poll:
    mfc0    $t3,$9
    mfc0    $t4,$13
    mfc0    $t7,$9
    andi    $t4,$t4,0x400
    bnez    $t4,.Lcompare_hit
     subu   $t5,$t7,$t2
    sltu    $t5,$t5,$t1
    bnez    $t5,.Lcompare_poll
     move   $t6,$t3
    b       .Lfailed
     nop
.Lcompare_hit:
    sw      $t6,0($a1)
    b       .Lopen
     sw     $t7,4($a1)
    .space VKW_CODE_BYTES-(.-vkw_clock_image)

/* Single primary read. Load the plan and warm the code before arming
 * CURRENT. From the primer through the closing Count triplet, all
 * clocks and values stay in registers. */
.balign 32
.globl vpf_clock_image
vpf_clock_image:
    addiu   $t0,$a0,VPF_CODE_BYTES
1:
    cache   0x14,0($a0)
    addiu   $a0,$a0,32
    bne     $a0,$t0,1b
     nop
    lw      $a2,0($a1)
    lw      $a3,4($a1)
    lw      $v1,8($a1)
    lw      $a0,12($a1)
    sync
    lui     $t0,0xa440
    lui     $t1,0x001c
    mfc0    $t2,$9
    ori     $t8,$zero,158
2:
    mfc0    $t3,$9
    lw      $t4,16($t0)
    subu    $t5,$t3,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lvpf_failed
     andi   $t4,$t4,0x3fe
    bne     $t4,$t8,2b
     nop
3:
    move    $t9,$t3
    mfc0    $t3,$9
    lw      $t4,16($t0)
    mfc0    $t7,$9
    subu    $t5,$t7,$t2
    sltu    $t5,$t5,$t1
    beqz    $t5,.Lvpf_failed
     andi   $t4,$t4,0x3fe
    beq     $t4,$t8,3b
     nop
    addiu   $t4,$t4,-160
    bnez    $t4,.Lvpf_failed
     move   $t8,$t7

    /* Sample refresh state before the primer. The primary read cannot
     * be displaced by RI MMIO or by publishing an earlier sample. */
.Lvpf_ri:
    mfc0    $t0,$9
    subu    $t1,$t0,$t8
    sltiu   $t1,$t1,2352
    bnez    $t1,.Lvpf_ri
     lui    $t2,0xa470
    lw      $v0,16($t2)
    mfc0    $t6,$9
    sw      $t0,72($a1)
    sw      $t6,76($a1)
.Lvpf_prime:
    mfc0    $t0,$9
    subu    $t1,$t0,$t8
    sltu    $t1,$t1,$v1
    bnez    $t1,.Lvpf_prime
     nop
    mfc0    $v1,$9
    lw      $a2,0($a2)
    or      $a2,$a2,$zero
    mfc0    $t7,$9
.Lvpf_probe:
    mfc0    $t0,$9
    subu    $t1,$t0,$t8
    sltu    $t1,$t1,$a0
    bnez    $t1,.Lvpf_probe
     nop

    /* Match the 3/5 and 3/3 stamp spacings in count_phase.h. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    lw      $a3,0($a3)
    or      $a3,$a3,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9

    sw      $t9,16($a1)
    sw      $t8,20($a1)
    sw      $v1,24($a1)
    sw      $t7,28($a1)
    sw      $a2,32($a1)
    sw      $t0,36($a1)
    sw      $t1,40($a1)
    sw      $t2,44($a1)
    sw      $t3,48($a1)
    sw      $t4,52($a1)
    sw      $t5,56($a1)
    sw      $a3,60($a1)
    sw      $v0,64($a1)
.Lvpf_blank:
    mfc0    $t0,$9
    subu    $t1,$t0,$t8
    sltiu   $t1,$t1,8192
    bnez    $t1,.Lvpf_blank
     lui    $t2,0xa440
    lw      $t3,16($t2)
    sw      $t3,68($a1)
    jr      $ra
     ori    $v0,$zero,1
.Lvpf_failed:
    jr      $ra
     move   $v0,$zero
    .space VPF_CODE_BYTES-(.-vpf_clock_image)

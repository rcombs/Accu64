    .globl TC_NAME(cpu),TC_NAME(cpu_end),TC_NAME(pi),TC_NAME(owner),TC_NAME(sp),TC_NAME(read)
#ifndef TC_HISTORY
    .globl TC_NAME(dp)
#endif
TC_NAME(cpu):
    addiu   $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $s8,64($sp)
    sd      $ra,72($sp)
    move    $s0,$a0
    move    $s1,$a1
    lui     $s2,0xa460
    lui     $s3,0xa404
    lui     $s4,0xa410
    move    $s7,$a2
    lw      $s8,TC_ORIGIN($s0)

    /* Finish stack/data preparation before the BANK bracket. The two
       structures are packed into one warmed scratch allocation. From
       the primer onward all data stays there or in registers. */
    move    $t0,$s0
#ifdef TC_HISTORY
    addiu   $t1,$s1,DC_LIVE_END
#else
    addiu   $t1,$s1,TC_TRACE_BYTES
#endif
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,1b
     nop
    move    $t0,$s7
    addiu   $t1,$s7,TC_NAME(cpu_end)-TC_NAME(cpu)
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync
    sru_refresh_poll
    beqz    $v1,TC_LOCAL(exit)
     nop
    sw      $v0,TC_BANK($s1)
    sw      $t7,TC_BANK+4($s1)
    lw      $v0,16($t9)
    sw      $v0,TC_BANK+8($s1)
    addiu   $t5,$t7,TC_BANK_AGE
3:  mfc0    $v0,$9
    subu    $v0,$v0,$t5
    bltz    $v0,3b
     nop
    lw      $t0,TC_PRIME($s0)
    lw      $t1,0($t0)
    or      $t1,$t1,$zero
    sw      $t1,TC_PRIME_WORD($s1)
    move    $a3,$zero
    addiu   $t9,$s7,TC_LOCAL(phase)-TC_NAME(cpu)+20
    accu_count_phase_jump $s8
TC_LOCAL(phase):
    .space  20
    b       TC_LOCAL(open)
     nop
TC_LOCAL(open):
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $s5,$9
    sw      $t0,TC_OPEN($s1)
    sw      $t1,TC_OPEN+4($s1)
    sw      $s5,TC_OPEN+8($s1)
    move    $a0,$zero

    lw      $t5,TC_PI_AGE($s0)
    ori     $v1,$zero,127
    addu    $t5,$t5,$s5
#ifdef TC_HISTORY
    lw      $a0,DC_PI_HALF($s1)
#endif
    bal     TC_LOCAL(at)
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t2,$9
TC_NAME(pi):
    sw      $v1,12($s2)           /* 128-byte cart-to-RAM PSB1 buffer. */
    sync
    mfc0    $t1,$9
    sw      $t0,TC_PI($s1)
    sw      $t1,TC_PI+4($s1)
    sw      $t2,TC_HALVES+0($s1)
#ifdef TC_HISTORY
    move    $a0,$zero
#endif

    lw      $t5,TC_SP_AGE($s0)
    lw      $v1,TC_OWNER_END($s0)
    addu    $t5,$t5,$s5
    addiu   $t5,$t5,-40
    bal     TC_LOCAL(at)
     nop
TC_NAME(owner):
    sw      $v1,4($s4)           /* Enabled only in mapped predecessor controls. */
    sync

    lw      $t5,TC_SP_AGE($s0)
    ori     $v1,$zero,0x00ad
    addu    $t5,$t5,$s5
    bal     TC_LOCAL(at)
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t2,$9
TC_NAME(sp):
    sw      $v1,16($s3)          /* Release the identical RSP clock in the SP sham. */
    sync
    mfc0    $t1,$9
    sw      $t0,TC_SP($s1)
    sw      $t1,TC_SP+4($s1)
    sw      $t2,TC_HALVES+4($s1)
    move    $s6,$zero
    move    $a3,$zero

#ifdef TC_HISTORY
    /* The RSP and PI are now autonomous. Shams and register reads
       share each opening and the final CPU continuation gate.
       Follow the value before recording its actual return. */
    .macro dc_insert age, trace, site
    lw      $v1,DC_REGISTER($s1)
    lw      $t5,\age($s1)
    addu    $t5,$t5,$s5
    move    $v0,$zero
    bal     TC_LOCAL(at)
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .globl  \site
\site:
    lw      $v0,0($v1)
    or      $v0,$v0,$zero
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t6,$9
    sw      $t0,\trace+DC_OPEN($s1)
    sw      $t1,\trace+DC_OPEN+4($s1)
    sw      $t2,\trace+DC_OPEN+8($s1)
    sw      $t3,\trace+DC_CLOSE($s1)
    sw      $t4,\trace+DC_CLOSE+4($s1)
    sw      $t6,\trace+DC_CLOSE+8($s1)
    sw      $v0,\trace+DC_VALUE($s1)
    .endm

    dc_insert DC_FIRST_AGE,DC_FIRST_TRACE,accu_dc_first
    dc_insert DC_SECOND_AGE,DC_SECOND_TRACE,accu_dc_second
    sw      $t0,TC_DP($s1)
    sw      $t3,TC_DP+4($s1)
    sw      $t1,TC_HALVES+8($s1)
    addiu   $t5,$s5,DC_DRAIN_DELAY
    lw      $t8,DC_SECOND_AGE($s1)
    addu    $t5,$t5,$t8
    bal     TC_LOCAL(at)
     nop
    mfc0    $t0,$9
    sw      $t0,DC_DRAIN($s1)

    lw      $t5,TC_TAP_AGE($s0)
    lw      $v1,TC_OBSERVE($s0)
    move    $v0,$zero
    addu    $t5,$t5,$s5
    bal     TC_LOCAL(marker_at)
     nop
    .purgem dc_insert
#else
    lw      $v0,TC_START($s0)
    lw      $v1,TC_END($s0)
    sw      $v0,0($s4)
    sync
    lw      $t5,TC_DP_AGE($s0)
    lw      $a0,TC_DP_HALF($s0)
    addu    $t5,$t5,$s5
    bal     TC_LOCAL(marker_at)
     nop
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t2,$9
TC_NAME(dp):
    sw      $v1,4($s4)
    sync
    mfc0    $t1,$9
    sw      $t0,TC_DP($s1)
    sw      $t1,TC_DP+4($s1)
    sw      $t2,TC_HALVES+8($s1)
    move    $a0,$zero

    lw      $t5,TC_TAP_AGE($s0)
    lw      $t6,TC_DP_AGE($s0)
    lw      $v1,TC_OBSERVE($s0)
    move    $v0,$zero
    subu    $t6,$t5,$t6
    sltiu   $t6,$t6,26
    bnez    $t6,TC_LOCAL(tap)
     addu   $t5,$t5,$s5
    bal     TC_LOCAL(at)
     nop
TC_LOCAL(tap):
#endif
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t2,$9
TC_NAME(read):
    lw      $v0,0($v1)          /* Same-PC dry control is a NOP. */
    or      $v0,$v0,$zero
    mfc0    $t1,$9
    sw      $t0,TC_CPU_TAP($s1)
    sw      $t1,TC_CPU_TAP+4($s1)
    sw      $t2,TC_HALVES+12($s1)
    sw      $v0,TC_CPU_WORD($s1)

    /* The RSP marker follows the local sample. Cause delivery is
       independently bracketed, including where it falls between offers. */
    addiu   $t5,$s5,TC_RETIRE_AGE
    bal     TC_LOCAL(marker_at)
     nop
    mfc0    $t0,$9
    lw      $t1,16($s3)
    lw      $t2,8($s4)
    lw      $t3,12($s4)
    lw      $t4,16($s2)
    mfc0    $t6,$9
    sw      $t0,TC_RETIRE($s1)
    sw      $t6,TC_RETIRE+4($s1)
    sw      $t1,TC_STATE($s1)
    sw      $t2,TC_STATE+4($s1)
    sw      $t3,TC_STATE+8($s1)
    sw      $t4,TC_STATE+12($s1)
    sw      $s6,TC_MARKER($s1)
    sw      $a3,TC_MARKER+4($s1)

    lw      $v1,TC_PROBE($s0)
    addiu   $t5,$s5,TC_PROBE_AGE
    bal     TC_LOCAL(at)
     nop
    mfc0    $t0,$9
    lw      $v0,0($v1)          /* First dependent RDRAM load after settlement. */
    or      $v0,$v0,$zero
    mfc0    $t1,$9
    sw      $t0,TC_ROW_TAP($s1)
    sw      $t1,TC_ROW_TAP+4($s1)
    sw      $v0,TC_ROW_WORD($s1)
    lui     $t0,0xa470
    lw      $t1,16($t0)
    sw      $t1,TC_RI_END($s1)
TC_LOCAL(exit):
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    /* Poll only CP0 before the final Count runway. After the first
       positive sample, the saved pair stays fixed for later offers. */
TC_LOCAL(marker_at):
    bnez    $a3,TC_LOCAL(at)
     addiu  $t8,$t5,-28
1:  mfc0    $t0,$9
    mfc0    $t6,$13
    andi    $t6,$t6,0x400
    bnez    $t6,2f
     subu   $t6,$t0,$t8
    bltz    $t6,1b
     move   $s6,$t0
    b       TC_LOCAL(at)
     nop
2:  mfc0    $a3,$9

    /* Open on the second half of the requested Count. Only the DPC
       sweep can advance one CPU clock to its first half. The two Count
       reads are three clocks apart. Twenty clocks after the second
       read cover arithmetic, transfers and delay slots.
       VR4300 UM §§4.6.5 and 6.3.3. A late caller still uses a valid
       address and is rejected by the recorded stamp. */
TC_LOCAL(at):
    addiu   $t8,$t5,-20
1:  mfc0    $t9,$9
    subu    $t9,$t9,$t8
    bltz    $t9,1b
     nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t9,$9
    nop
    nop
    subu    $t7,$t9,$t7
    addiu   $t7,$t7,-2
    subu    $t9,$t5,$t9
    sll     $t9,$t9,1
    addu    $t9,$t9,$t7
    addiu   $t9,$t9,-20
    addu    $t9,$t9,$a0
    sll     $t9,$t9,2
    addiu   $t7,$s7,3f-TC_NAME(cpu)
    subu    $t9,$t7,$t9
    subu    $t8,$t7,$t9
    sltiu   $t8,$t8,113
    bnez    $t8,2f
     nop
    move    $t9,$t7
2:  jr      $t9
     nop
    .space  28*4
3:  jr      $ra
     nop
    .balign 32
TC_NAME(cpu_end):

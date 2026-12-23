#include "sp_word_service_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.sp_word_service,"a",@progbits
    .balign 32
    .globl accu_sws_image, accu_sws_more, accu_sws_release, accu_sws_load
accu_sws_image:
    /* a0 capture, a1 timed alias, a2 cached buffer, a3 Count offset
       with its high bit set for the cached lead-in control. */
    addiu   $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $fp,72($sp)
    move    $s0,$a0
    move    $s1,$a1
    srl     $s2,$a3,31
    xori    $s2,$s2,1
    sll     $s2,$s2,29
    or      $s2,$s2,$a2
    andi    $s3,$a3,0xffff
    lui     $s4,0xa404
    bal     .Lpc
     nop
.Lpc:
    addiu   $t0,$ra,accu_sws_image-.Lpc
    addiu   $t1,$t0,SWS_IMAGE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    .irp off,0,16,32,48,64,80,96,112,128,144,160,176,192,208,224,240
    lw      $t0,\off($a2)       /* Warm the whole rotating cached control. */
    .endr
    sync

    /* Match the #1036 190-to-192 halfline launch with H_START closed.
       Only MMIO and registers are touched after warming. */
    lui     $a1,0xa440
    mfc0    $t1,$9
    lui     $t2,0x20
    addu    $t1,$t1,$t2
    ori     $t3,$zero,190
2:  lw      $s7,16($a1)
    mfc0    $t0,$9
    andi    $t4,$s7,0x3fe
    subu    $t0,$t0,$t1
    bgez    $t0,.Ltimeout
     nop
    bne     $t4,$t3,2b
     nop
3:  lw      $s7,16($a1)
    mfc0    $t0,$9
    andi    $t4,$s7,0x3fe
    subu    $t0,$t0,$t1
    bgez    $t0,.Ltimeout
     nop
    beq     $t4,$t3,3b
     addiu  $t5,$t4,-192
    bnez    $t5,.Ltimeout
     ori    $t0,$zero,1       /* SP_STATUS.CLEAR_HALT. */
    mfc0    $s5,$9
accu_sws_release:
    sw      $t0,16($s4)
    sync
    mfc0    $s6,$9

    /* The main arms share a rotating KSEG1 lead-in. The companion
       runs the same instructions through KSEG0. Stop ahead of the
       opening cursor read and record the overrun. */
    addu    $s3,$s3,$s5
    addiu   $t8,$s3,-SWS_LEAD_END
    move    $fp,$zero
    move    $v1,$zero
4:  andi    $t0,$fp,63
    sll     $t0,$t0,2
    addu    $t0,$s2,$t0
    lw      $t1,0($t0)
    addiu   $fp,$fp,1
    xor     $v1,$v1,$t1
    mfc0    $a0,$9
    nop
    subu    $t0,$a0,$t8
    bltz    $t0,4b
     nop

    .macro sws_gate target
1:  mfc0    $t0,$9
    nop
    subu    $t0,$t0,\target
    bltz    $t0,1b
     nop
    .endm

    addiu   $t8,$s3,-SWS_BEFORE_LEAD
    sws_gate $t8
    mfc0    $s2,$9
    lw      $a1,4($s4)
    mfc0    $a3,$9
    addiu   $a2,$s3,SWS_MATCH_AGE
    move    $t5,$zero
    move    $t6,$zero
    move    $t7,$zero
    sws_gate $s3

    /* VR4300 UM §6.3.3. The Count samples enclose the same load
       PCs in both aliases. A dependent copy waits for the first
       word before its timestamp. The final copies wait for all
       returned data. No MMIO or stores occur during this window. */
    mfc0    $t1,$9
accu_sws_load:
    lw      $t4,0($s1)
    or      $t4,$t4,$zero
    mfc0    $t2,$9
accu_sws_more:
    lw      $t5,4($s1)
    lw      $t6,8($s1)
    lw      $t7,12($s1)
    or      $t5,$t5,$zero
    or      $t6,$t6,$zero
    or      $t7,$t7,$zero
    mfc0    $t3,$9

    mfc0    $t8,$9
    lw      $t9,4($s4)
    mfc0    $v0,$9
    sws_gate $a2
    mfc0    $s1,$9
    lw      $s3,4($s4)
    mfc0    $t0,$9
    nop
    sw      $s5,SWS_RELEASE($s0)
    sw      $s6,SWS_RELEASE+4($s0)
    sw      $s7,SWS_BEAM($s0)
    sw      $fp,SWS_LEAD($s0)
    sw      $v1,SWS_LEAD+4($s0)
    sw      $a0,SWS_LEAD+8($s0)
    sw      $s2,SWS_BEFORE($s0)
    sw      $a3,SWS_BEFORE+4($s0)
    sw      $a1,SWS_BEFORE+8($s0)
    sw      $t1,SWS_OPEN($s0)
    sw      $t2,SWS_FIRST($s0)
    sw      $t3,SWS_CLOSE($s0)
    sw      $t4,SWS_DATA($s0)
    sw      $t5,SWS_DATA+4($s0)
    sw      $t6,SWS_DATA+8($s0)
    sw      $t7,SWS_DATA+12($s0)
    sw      $t8,SWS_AFTER($s0)
    sw      $v0,SWS_AFTER+4($s0)
    sw      $t9,SWS_AFTER+8($s0)
    sw      $s1,SWS_MATCH($s0)
    sw      $t0,SWS_MATCH+4($s0)
    sw      $s3,SWS_MATCH+8($s0)
    b       .Lreturn
     ori    $v0,$zero,1
.Ltimeout:
    move    $v0,$zero
.Lreturn:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .org accu_sws_image+SWS_IMAGE_BYTES

    .balign 32
    .globl accu_max_train, accu_max_train_end
accu_max_train:
    /* a0 state, a1 cached or uncached alias, a2 absolute Count
       deadline, a3 nonzero for the paced uncached train. Count
       advances every two CPU clocks (VR4300 manual §6.3.3). */
    lw      $t3,68($a0)
    lw      $t4,72($a0)
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a2
    bgez    $t0,2f
     andi   $t0,$t3,63
    sll     $t0,$t0,2
    addu    $t0,$t0,$a1
    lw      $t1,0($t0)
    xor     $t4,$t4,$t1
    beqz    $a3,1b
     addiu  $t3,$t3,1
    .rept 72
    nop
    .endr
    b       1b
     nop
2:  sw      $t3,68($a0)
    jr      $ra
     sw     $t4,72($a0)
    .org accu_max_train+0x180
accu_max_train_end:

    .balign 32
    .globl accu_max_spacing, accu_max_spacing_end, accu_max_spacing_back, accu_max_spacing_load
accu_max_spacing:
    /* a0 is the clock record, a1 the uncached ring, a2 the relative
       deadline and a3 its Count origin. At zero gap the hot sequence
       follows max_cpu_until, including the dependent XOR in the
       loop-back delay slot (VR4300 manual §§4.6.5 and 6.3.3). */
    lw      $t3,0($a0)
    lw      $t4,4($a0)
    b       1f
     mfc0   $t5,$9
    .org accu_max_spacing+0x24
    .rept 6
    nop
    .endr
1:  mfc0    $t0,$9
    subu    $t0,$t0,$a3
    sltu    $t0,$t0,$a2
    beqz    $t0,2f
     andi   $t0,$t3,63
    sll     $t0,$t0,2
    addu    $t0,$t0,$a1
accu_max_spacing_load:
    lw      $t1,0($t0)
    addiu   $t3,$t3,1
accu_max_spacing_back:
    b       1b
     xor    $t4,$t4,$t1
2:  mfc0    $t6,$9
    sw      $t3,0($a0)
    sw      $t4,4($a0)
    sw      $t5,8($a0)
    jr      $ra
     sw     $t6,12($a0)
    .org accu_max_spacing+0x80
accu_max_spacing_end:
    .set pop

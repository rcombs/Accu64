#include "ri_refresh_gate_layout.h"

    .section .rodata.ri_refresh_gate,"a",@progbits
    .balign 32
    .set push
    .set noreorder
    .set noat
    .globl rfg_sampler
rfg_sampler:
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
    lui     $s1,0xa470
    lw      $s2,RFG_ORIGIN($s0)
    lw      $s3,RFG_FIRST($s0)
    lw      $s4,RFG_OPEN($s0)
    lw      $s5,RFG_CLOSE($s0)
    lw      $s6,RFG_MODE($s0)
    addiu   $s7,$s0,RFG_TRACE
    addiu   $t9,$s7,RFG_SAMPLES*RFG_SAMPLE_BYTES
    lui     $t7,1                   /* BANK */
    lui     $t8,2                   /* ENABLE */
    lw      $v1,RFG_EXPECT_BANK($s0)
    move    $v0,$zero              /* completed gates */
    move    $a0,$zero              /* previous sampled RI word */
    /* Save the caller first, then warm the whole copied image. */
    addiu   $t0,$a1,RFG_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    move    $a1,$zero              /* latest observed edge's closing Count */
    move    $a2,$zero              /* pending gate readback */

    /* Count is half PClock (VR4300 manual §6.3.3). Offsets are
       relative to the guard's rising-edge witness, including across wrap.
       Keep the regular RI reads away from the predicted BANK transition.
       A read on the opportunity can itself perturb the observation. */
.Lschedule:
    beq     $s7,$t9,.Lfinish
     move   $t6,$s3
    bnez    $v0,.Lafter_open
     sltu   $t0,$s4,$s3
    bnez    $t0,.Lopen
     nop
    b       .Lsample
     nop
.Lafter_open:
    addiu   $t0,$v0,-1
    bnez    $t0,.Lsample
     sltu   $t0,$s5,$s3
    bnez    $t0,.Lclose
     nop

.Lsample:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t1,$t0,$t6
    bnez    $t1,.Lsample
     nop
    lw      $t1,16($s1)
    mfc0    $t2,$9
    subu    $t2,$t2,$s2
    xor     $t3,$t1,$a0
    and     $t3,$t3,$t7
    beqz    $a0,3f
     sw     $t0,0($s7)
    beqz    $t3,3f
     nop
    move    $a1,$t2
3:  sw      $t1,8($s7)
    beqz    $a2,5f
     sw     $t2,4($s7)
    sw      $t1,12($a2)
    move    $a2,$zero
5:    move    $a0,$t1
    addiu   $s7,$s7,RFG_SAMPLE_BYTES
    b       .Lschedule
     addiu  $s3,$s3,RFG_SAMPLE_STEP

.Lopen:
    move    $t6,$s4
    addiu   $t5,$s0,RFG_OPEN_STAMP
    b       .Ledge
     nop
.Lclose:
    move    $t6,$s5
    addiu   $t5,$s0,RFG_CLOSE_STAMP
.Ledge:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t1,$t0,$t6
    bnez    $t1,.Ledge
     nop
    lw      $t3,16($s1)
    /* Validate the settled opening before any write. Treat a missed
       close admission as a reason to restore, even on an invalid run. */
    bnez    $v0,.Lrestore_word
     move   $t4,$t3
    subu    $t1,$s5,$s4
    sltiu   $t1,$t1,RFG_MAX_HOLD+1
    beqz    $t1,.Lfinish
     and    $t1,$t3,$t7
    bne     $t1,$v1,.Lfinish
     and    $t1,$t3,$t8
    beqz    $t1,.Lfinish
     xor    $t1,$t3,$a0
    bnez    $t1,.Lfinish
     subu   $t1,$t0,$a1
    beqz    $a1,.Lfinish
     sltiu  $t1,$t1,RFG_SETTLED
    bnez    $t1,.Lfinish
     addiu  $t1,$s6,-RFG_GATE
    move    $a3,$t3                /* original fields and bank for restoration */
    bnez    $t1,.Lstore
     nop
    xor     $t4,$t3,$t8
    b       .Lstore
     nop
.Lrestore_word:
    addiu   $t1,$s6,-RFG_GATE
    bnez    $t1,.Lclose_control
     nop
    b       .Lstore
     move   $t4,$a3
.Lclose_control:
    beqz    $s6,.Lstore
     subu   $t1,$t0,$a1
    sltiu   $t1,$t1,RFG_SETTLED
    bnez    $t1,.Lfinish
     xor    $t1,$t3,$a0
    bnez    $t1,.Lfinish
     nop
.Lstore:
    mfc0    $t0,$9
    beqz    $s6,4f
     nop
    sw      $t4,16($s1)
4:  sync
    mfc0    $t2,$9
    subu    $t0,$t0,$s2
    subu    $t2,$t2,$s2
    sw      $t0,0($t5)
    sw      $t2,4($t5)
    sw      $t3,8($t5)
    /* Echo at the next scheduled RI read. Issuing an extra read here
       congested the bridge and delayed that scheduled observation. */
    addiu   $v0,$v0,1
    b       .Lschedule
     move   $a2,$t5

.Lfinish:
    /* Retain partial traces. The shared guard resumes before grading,
       and its fault hook also re-enables refresh on exception. */
    addiu   $t0,$s0,RFG_TRACE
    subu    $t0,$s7,$t0
    sw      $t0,RFG_USED($s0)
    sw      $v0,RFG_STAGE($s0)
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
    .org rfg_sampler+RFG_CODE_BYTES
    .set pop

    /* RHE1. Same copied PC for the dry control and the expected hang.
       a0 = output, a1 = image, a2 = projected origin, a3 = read age.
       VR4300 UM §6.3.3: CP0 Count at half PClock. No data references
       except RI_REFRESH from the first deadline until re-enable. */
    .balign 32
    .set push
    .set noreorder
    .globl rhe_sampler
rhe_sampler:
    addiu   $t0,$a1,RFG_CODE_BYTES
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    sync
    lui     $t0,0xa470
    lui     $t1,2
    addu    $t2,$a2,$a3
    addiu   $t3,$a2,17100
    mfc0    $t4,$9
    subu    $t4,$t4,$t2
    bgez    $t4,5f
     move   $v0,$zero
2:  mfc0    $t4,$9
    subu    $t5,$t4,$t2
    bltz    $t5,2b
     nop
    lw      $t5,16($t0)
    and     $t6,$t5,$t1
    beqz    $t6,5f
     xor    $t6,$t5,$t1
    mfc0    $t7,$9
    sw      $t6,16($t0)
    sync
    lw      $t8,16($t0)
    mfc0    $t9,$9
3:  mfc0    $v1,$9
    subu    $t6,$v1,$t3
    bltz    $t6,3b
     nop
    lw      $t6,16($t0)
    or      $t6,$t6,$t1
    mfc0    $a1,$9
    sw      $t6,16($t0)
    sync
    lw      $t6,16($t0)
    mfc0    $a3,$9
    sw      $t4,0($a0)
    sw      $t7,4($a0)
    sw      $t9,8($a0)
    sw      $a1,12($a0)
    sw      $a3,16($a0)
    sw      $t5,20($a0)
    sw      $t8,24($a0)
    sw      $t6,28($a0)
    li      $v0,1
5:  jr      $ra
     nop
    .org rhe_sampler+RFG_CODE_BYTES
    .set pop

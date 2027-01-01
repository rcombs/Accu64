/* Installed after the PCS1 image. Keep the common WR_LEN and phase
 * triplet. The branch loop supplies two clocks per iteration and the
 * odd landing adds one clock (VR4300 User's Manual §§4.2, 6.3.3). */
    /* Enter the next slot at the programmed Count and its first CPU
       half. A missed gate opens immediately after the bounded setup
       and stays distinguishable in the retained Count bracket. */
    .macro pds_wait
    mfc0    $t0,$9
    mfc0    $t1,$9
    subu    $a2,$s1,$t1
    sll     $a2,$a2,1
    subu    $t0,$t1,$t0
    addiu   $t0,$t0,-1
    addu    $a2,$a2,$t0
    addiu   $a2,$a2,-15
    bgez    $a2,.Lpds_delay\@
     nop
    move    $a2,$zero
.Lpds_delay\@:
    srl     $t1,$a2,1
    andi    $a2,$a2,1
.Lpds_countdown\@:
    bnez    $t1,.Lpds_countdown\@
     addiu  $t1,$t1,-1
    beqz    $a2,.Lpds_gate\@
     nop
    nop
.Lpds_gate\@:
    .endm

    .balign 32
    .globl pds_dispatch,pds_read,pds_idle,pds_cause,pds_save_jump,pds_end
    .globl pds_publish_select,pds_publish_age,pds_done,pds_completion_age
    .globl pds_prime_other,pds_prime_other_lo,pds_prime_resume,pds_clear_prime,pds_ref_end
pds_dispatch:
    srl     $t0,$s1,1
    andi    $t1,$s1,1
1:  bnez    $t0,1b
     addiu  $t0,$t0,-1
    beqz    $t1,2f
     move   $t6,$zero
    nop
2:  mfc0    $t3,$9
    mfc0    $t5,$9
pds_read:
    lw      $t6,0($s2)
    or      $t6,$t6,$zero
    mfc0    $t7,$9
    mfc0    $t4,$9

    /* Every active visit enters the Cause loop at the same independent
       late gate. This keeps a longer LW from moving the completion
       brackets merely by shifting the poll schedule. */
    move    $v0,$zero
    move    $a3,$zero
    move    $t2,$zero
pds_clear_prime:
    move    $t8,$zero
    move    $t9,$zero
    move    $s2,$zero
pds_idle:
    nop
    nop
pds_publish_select:
    b       pds_completion_wait
     nop
    /* An independent observer visit makes this one extra read after
       closing the primary bracket. Its own gate and returned word
       survive separately from the original read. */
    lui     $v1,0xa048
pds_publish_age:
    addiu   $s1,$s3,0
    pds_wait
    mfc0    $t8,$9
    lw      $s2,0($v1)
    or      $s2,$s2,$zero
    mfc0    $t9,$9
pds_completion_wait:
pds_completion_age:
    addiu   $s1,$s3,2048
    pds_wait
    addiu   $a2,$s3,8192
pds_cause:
    mfc0    $t1,$9
    mfc0    $v0,$13
    mfc0    $t2,$9
    andi    $t0,$v0,0x400
    bnez    $t0,4f
     subu   $t0,$t2,$a2
    bltz    $t0,pds_cause
     move   $a3,$t1
4:
pds_done:
    sw      $t3,PBP_LAST_VALUE($s0)
    sw      $t4,PBP_CAUSE_OPEN($s0)
    sw      $t8,PBP_CAUSE_CLOSE($s0)
    sw      $t9,PBP_END_CAUSE($s0)
    sw      $s2,PBR_PREV_CAUSE($s0)
pds_save_jump:
    b       pds_save_jump
     nop
    .balign 32
pds_end:

    /* Optional read of the base-RAM control page before the existing
       destination prime and the absolute WR_LEN phase gate. t8 retains
       the dependent value until after the observation closes. */
pds_prime_other:
    lui     $t4,0
pds_prime_other_lo:
    ori     $t4,$t4,0
    lw      $t8,0($t4)
pds_prime_resume:
    b       pds_prime_resume
     or     $t8,$t8,$zero

    .balign 32
pds_ref_end:

#include "vi_publication_layout.h"
#include "vi_reenable_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata
    .balign 32
    .globl vrq_image, vrq_end, vrq_enable, vrq_read, vrq_control
    .globl vrs_dispatch, vrs_prepare, vrs_load, vrs_end
    .globl vrq_warm_limit

    /* The half-rate Count (VR4300 User's Manual, Count register)
       gives the CPU half from each three-clock stamp pair. */
    .macro vrq_open a,b,c
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    .rept 4
    nop
    .endr
    mfc0    \c,$9
    .endm

    .macro vrq_close a,b,c
    mfc0    \a,$9
    nop
    nop
    mfc0    \b,$9
    nop
    nop
    mfc0    \c,$9
    .endm

    .macro vrq_store off,a,b,c,d,e,f,g
    sw      \a,\off($s0)
    sw      \b,\off+4($s0)
    sw      \c,\off+8($s0)
    sw      \d,\off+12($s0)
    sw      \e,\off+16($s0)
    sw      \f,\off+20($s0)
    sw      \g,\off+24($s0)
    .endm

vrq_image:
    move    $t0,$sp
    addiu   $sp,$a0,VRQ_STACK_BASE
    sd      $t0,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    sd      $ra,72($sp)
    move    $s0,$a0
    move    $s6,$a2
    move    $s7,$a1
vrq_warm_limit:
    addiu   $t1,$a1,vrq_end-vrq_image
    move    $t0,$a1
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    sync
    /* Warm both separate cache ranges before the beam anchor. The
       original VPS worker returns directly to this sampler after
       disabling VI. No code fill or C work falls inside the hold. */
    jalr    $s6
     move   $a1,$s6
    bnez    $v0,.Lvrq_exit
     lw     $t1,VPS_EDGE+16($s0)
    addiu   $s0,$s0,VRQ_TIMED_WORK
    lui     $s1,0xa440
    lw      $s2,VRQ_ORIGIN($s0)
    lw      $s3,VRQ_TARGET($s0)
    lw      $t0,VRQ_LAG($s0)
    addu    $s3,$s3,$t1
    lw      $t1,VRQ_ARM($s0)
    lw      $a3,VRQ_PHASE($s0)
vrs_dispatch:
    sll     $t0,$t0,2
    addiu   $s4,$s7,.Lvrq_read_open-vrq_image
.Lvrs_return:
    subu    $s4,$s4,$t0
    beqz    $t1,2f
     move   $s5,$s4
    addiu   $s5,$s7,.Lvrq_control_first-vrq_image
2:  addiu   $s6,$zero,2
    addiu   $t9,$s7,.Lvrq_enable_pad-vrq_image+20
3:  mfc0    $t3,$9
    subu    $t3,$t3,$s3
    bltz    $t3,3b
     nop
    accu_count_phase_jump $s2
.Lvrq_enable_pad:
    .rept 5
    nop
    .endr
    b       .Lvrq_enable_open
     addiu  $k1,$s3,VRQ_LATE_AGE
    .balign 32
.Lvrq_enable_open:
    nop
    nop
    vrq_open $a0,$a1,$a2
vrq_enable:
    sw      $s6,0($s1)
    vrq_close $a3,$t7,$t8
    jr      $s5
     nop

.Lvrq_control_first:
    vrq_open $s2,$s3,$s5
vrq_control:
    lw      $v1,0($s1)
    or      $v1,$v1,$zero
    vrq_close $s6,$s7,$t9
    jr      $s4
     nop

    /* One CPU clock per extra slot. Both arms join this same sled.
       The opening through the dependent close has no trace stores. */
    .rept VRQ_MAX_LAG
    nop
    .endr
.Lvrq_read_open:
    vrq_open $t4,$t5,$t6
vrq_read:
    lw      $v0,16($s1)
    or      $v0,$v0,$zero
    vrq_close $t0,$t1,$t2
    vrq_store VRQ_CURRENT,$t4,$t5,$t6,$t0,$t1,$t2,$v0
    sw      $a0,VRQ_OFFER($s0)
    sw      $a1,VRQ_OFFER+4($s0)
    sw      $a2,VRQ_OFFER+8($s0)
    sw      $a3,VRQ_OFFER+12($s0)
    sw      $t7,VRQ_OFFER+16($s0)
    sw      $t8,VRQ_OFFER+20($s0)
    lw      $t0,VRQ_ARM($s0)
    bnez    $t0,4f
     nop
    vrq_open $s2,$s3,$s5
    lw      $v1,0($s1)
    or      $v1,$v1,$zero
    vrq_close $s6,$s7,$t9
4:  vrq_store VRQ_CONTROL,$s2,$s3,$s5,$s6,$s7,$t9,$v1
    /* Only the sibling reads RI again, after both measured reads.
       Keep the later CURRENT check on the same warmed path. A C
       round trip here can miss the first-new-line deadline. */
    lw      $t0,VRQ_PROBE_PORT($s0)
    lui     $t1,0xa470
    bne     $t0,$t1,5f
     nop
    mfc0    $t2,$9
    lw      $t3,16($t0)
    mfc0    $t4,$9
    sw      $t2,VRQ_BANK_AFTER($s0)
    sw      $t3,VRQ_BANK_AFTER+4($s0)
    sw      $t4,VRQ_BANK_AFTER+8($s0)
5:  lw      $t1,VRQ_LATE_AT($s0)
    beqz    $t1,6f
     nop
    lw      $t0,VPS_EDGE+16-VRQ_TIMED_WORK($s0)
    addu    $k1,$t0,$t1
6:  mfc0    $t0,$9
    subu    $t0,$t0,$k1
    bltz    $t0,6b
     nop
    vrq_open $t4,$t5,$t6
    lw      $v0,16($s1)
    or      $v0,$v0,$zero
    vrq_close $t0,$t1,$t2
    vrq_store VRQ_LATE,$t4,$t5,$t6,$t0,$t1,$t2,$v0
    move    $v0,$zero
.Lvrq_exit:
    ld      $t0,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $ra,72($sp)
    jr      $ra
     move   $sp,$t0
    .balign 32
vrq_end:

    /* Extended profiles install this runway and patch the two setup
       words and the first-read operand. The enable, sled, opening and
       closing PCs are unchanged. The bank sibling alone reads RI in
       the hold between disabling and re-enabling VI. */
vrs_prepare:
    lw      $k0,VRQ_PROBE_PORT($s0)
    lui     $t2,0xa470
    beq     $k0,$t2,1f
     nop
    lui     $t2,0xa43f
    ori     $t2,$t2,0xfff0
    bne     $k0,$t2,2f
     nop
1:
    mfc0    $t2,$9
    lw      $t3,16($k0)
    mfc0    $t4,$9
    sw      $t2,VRQ_BANK_BEFORE($s0)
    sw      $t3,VRQ_BANK_BEFORE+4($s0)
    sw      $t4,VRQ_BANK_BEFORE+8($s0)
2:  sll     $t0,$t0,2
    b       .Lvrs_return
     addiu  $s4,$s7,.Lvrq_read_open-vrq_image
vrs_load:
    lw      $v0,16($k0)
    .balign 32
vrs_end:
    .set pop

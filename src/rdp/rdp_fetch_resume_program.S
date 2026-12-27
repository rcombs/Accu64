#include "rdp_fetch_resume_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rdp_fetch_resume_image,"a",@progbits
    .balign 32
    .globl frt_image, frt_image_end, frt_body, frt_call, frt_resume
    .globl frt_count, frt_clock, frt_zero

    /* The same three reads resolve the Count half at both endpoints.
       Count ticks at half PClock (VR4300 UM §6.3.3). */
    .macro opening first,half,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \half,$9
    nop
    nop
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro closing first,half,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \half,$9
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro record base,off,first,half,last
    sw     \first,\off(\base)
    sw     \half,\off+4(\base)
    sw     \last,\off+8(\base)
    .endm

frt_image:
    /* a0: live cached ledger, a1: body PC, a2: origin, a3: phase */
    daddiu $sp,$sp,-80
    sd     $ra,0($sp)
    sd     $s0,8($sp)
    sd     $s1,16($sp)
    sd     $s2,24($sp)
    sd     $s3,32($sp)
    sd     $s4,40($sp)
    sd     $s5,48($sp)
    sd     $s6,56($sp)
    sd     $s7,64($sp)
    move   $s0,$a0
    move   $s1,$a1
    move   $s2,$a2
    move   $s3,$a3
    lui    $a1,0xa410
    lw     $s7,FRT_POINTER($s0)

    /* Warm every instruction line, including the aliased body, and
       all ledger lines before waiting for the BANK edge. */
    li     $s4,FRT_CODE
    addiu  $t1,$s4,FRT_IMAGE_BYTES
    move   $t0,$s4
1:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,1b
     nop
    move   $t0,$s0
    addiu  $t1,$s0,FRT_SAMPLE_BYTES
2:  lw     $t2,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    sync
    sru_refresh_poll
    beqz   $v1,.Lexit
     move  $s5,$t7
    sw     $v0,FRT_EDGE($s0)
    sw     $s5,FRT_EDGE+4($s0)
    lw     $t0,16($t9)
    sw     $t0,FRT_RI($s0)
3:  mfc0   $t0,$9
    subu   $t0,$t0,$s5
    sltiu  $t0,$t0,FRT_SETTLE
    bnez   $t0,3b
     nop
    bal    .Lreference
     addiu $a0,$s0,FRT_BEFORE

    /* This is the final uncached access before the call. The two
       primers use one LW PC and the same cached launch path. */
    mfc0   $t0,$9
    lw     $t1,0($s7)
    or     $t1,$t1,$zero
    mfc0   $t2,$9
    record $s0,FRT_PRIME,$t0,$t2,$t1
    addiu  $s5,$s5,FRT_LAUNCH
    subu   $t0,$s5,$t2
    slti   $t0,$t0,8
    bnez   $t0,.Lexit
     nop
4:  mfc0   $t0,$9
    subu   $t0,$t0,$s5
    bltz   $t0,4b
     nop
    move   $a3,$s3
    addiu  $t9,$s4,.Lrunway-frt_image+20
.Lphase_gate:
    accu_count_phase_jump $s2
.Lrunway:
    .rept 5
    nop
    .endr
    b      .Lcall
     nop
.Lcall:
    opening $s5,$s6,$k0
frt_call:
    jalr   $s1
     nop
frt_resume:
    /* The first warmed instruction after JR is an independent MFC0.
       Neither close stamp consumes the result of a body or delay-slot LW. */
    closing $t3,$t4,$t5
    record $s0,FRT_OPEN,$s5,$s6,$k0
    record $s0,FRT_CLOSE,$t3,$t4,$t5
    sw     $t0,FRT_COUNT($s0)
    sw     $t2,FRT_CLOCK($s0)
    sw     $v0,FRT_TAG($s0)
    bal    .Lreference
     addiu $a0,$s0,FRT_AFTER
    lui    $t0,0xa470
    lw     $t1,16($t0)
    sw     $t1,FRT_RI+4($s0)
    ori    $t0,$zero,1
    sw     $t0,FRT_DONE($s0)
.Lexit:
    ld     $ra,0($sp)
    ld     $s0,8($sp)
    ld     $s1,16($sp)
    ld     $s2,24($sp)
    ld     $s3,32($sp)
    ld     $s4,40($sp)
    ld     $s5,48($sp)
    ld     $s6,56($sp)
    ld     $s7,64($sp)
    jr     $ra
     daddiu $sp,$sp,80

.Lreference:
    /* Same-PC cached CLOCK witness at phase zero on both sides. */
    move   $a3,$zero
    b      .Lphase_gate
     addiu $t9,$s4,.Lref_runway-frt_image+20
.Lref_runway:
    .rept 5
    nop
    .endr
    b      .Lref_open
     nop
.Lref_open:
    opening $t0,$t1,$t2
    lw     $t3,16($a1)
    or     $t3,$t3,$zero
    closing $t4,$t5,$t6
    record $a0,0,$t0,$t1,$t2
    record $a0,12,$t4,$t5,$t6
    jr     $ra
     sw    $t3,24($a0)

    .org frt_image+FRT_BODY_OFFSET
frt_body:
    or     $t0,$zero,$zero
    or     $t2,$zero,$zero
    nop
    ori    $v0,$zero,FRT_MARK
    nop
    nop
    jr     $ra
     nop
    .org frt_image+FRT_IMAGE_BYTES
frt_image_end:
frt_count:
    mfc0   $t0,$9
frt_clock:
    lw     $t2,16($a1)
frt_zero:
    or     $t2,$zero,$zero
    .set pop

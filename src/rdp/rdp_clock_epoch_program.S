#include "rdp_clock_epoch.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dpc_clock_epoch_image,"a",@progbits
    .balign 32
    .globl dce_image, dce_body, dce_store_old, dce_clock0, dce_clock1, dce_status0, dce_status1
    .globl dce_call_slot

    .macro dce_open first,middle,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \middle,$9
    nop
    nop
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro dce_close first,middle,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \middle,$9
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro dce_record base,offset,first,middle,last
    sw     \first,\offset(\base)
    sw     \middle,\offset+4(\base)
    sw     \last,\offset+8(\base)
    .endm

dce_image:
    /* a0: fixed cache lines, a1: body PC, a2: DPC origin, a3: launch. */
    daddiu $sp,$sp,-64
    sd     $ra,0($sp)
    sd     $s0,8($sp)
    sd     $s1,16($sp)
    sd     $s2,24($sp)
    sd     $s3,32($sp)
    sd     $s4,40($sp)
    sd     $s5,48($sp)
    sd     $s6,56($sp)
    move   $s0,$a0
    move   $s1,$a1
    move   $s2,$a2
    move   $s3,$a3
    lui    $a1,0xa410
    li     $a2,DCE_STORE
    li     $s4,DCE_CODE
    addiu  $t1,$s4,DCE_IMAGE_BYTES
    move   $t0,$s4
1:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,1b
     nop
    move   $t0,$s0
    addiu  $t1,$s0,DCE_SAMPLE_BYTES
2:  lw     $t2,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    sync
    sru_refresh_poll
    beqz   $v1,.Lexit
     move  $s5,$t7
    sw     $v0,DCE_EDGE($s0)
    sw     $s5,DCE_EDGE+4($s0)
    lw     $t0,16($t9)
    sw     $t0,DCE_RI($s0)
3:  mfc0   $t0,$9
    subu   $t0,$t0,$s5
    sltiu  $t0,$t0,DCE_BANK_SETTLE
    bnez   $t0,3b
     nop

    bal    .Lreference
     addiu $a0,$s0,DCE_REF_BEFORE
    move   $a3,$s3
    addiu  $t9,$s4,.Lrunway-dce_image+20
.Lphase_gate:
    accu_count_phase_jump $s2
.Lrunway:
    .rept 5
    nop
    .endr
    b      .Lcall
     nop
.Lcall:
    dce_open $s5,$s6,$k0
    jalr   $s1
dce_call_slot:
     nop
    dce_close $t6,$t7,$t8
    /* The body retains all Count and register witnesses in registers
       until this warmed return, with no sample stores in the bracket. */
    dce_record $s0,DCE_OPEN,$s5,$s6,$k0
    dce_record $s0,DCE_CLOSE,$t6,$t7,$t8
    sw     $t0,DCE_COUNTS($s0)
    sw     $t1,DCE_COUNTS+4($s0)
    sw     $t3,DCE_COUNTS+8($s0)
    sw     $t5,DCE_COUNTS+12($s0)
    sw     $t2,DCE_VALUES($s0)
    sw     $t4,DCE_VALUES+4($s0)
    sw     $v0,DCE_TAG($s0)
    bal    .Lreference
     addiu $a0,$s0,DCE_REF_AFTER
    lui    $t0,0xa470
    lw     $t1,16($t0)
    sw     $t1,DCE_RI+4($s0)
    ori    $t0,$zero,1
    sw     $t0,DCE_DONE($s0)
.Lexit:
    ld     $ra,0($sp)
    ld     $s0,8($sp)
    ld     $s1,16($sp)
    ld     $s2,24($sp)
    ld     $s3,32($sp)
    ld     $s4,40($sp)
    ld     $s5,48($sp)
    ld     $s6,56($sp)
    jr     $ra
     daddiu $sp,$sp,64

.Lreference:
    /* Both external witnesses use the same LW PC and CPU/RCP phase. */
    move   $a3,$zero
    b      .Lphase_gate
     addiu $t9,$s4,.Lref_runway-dce_image+20
.Lref_runway:
    .rept 5
    nop
    .endr
    b      .Lref_open
     nop
.Lref_open:
    dce_open $t0,$t1,$t2
    lw     $t3,16($a1)
    or     $t3,$t3,$zero
    dce_close $t4,$t5,$t6
    dce_record $a0,0,$t0,$t1,$t2
    dce_record $a0,12,$t4,$t5,$t6
    jr     $ra
     sw    $t3,24($a0)

    .org dce_image+DCE_BODY
dce_body:
    /* Optional dependent store, then the original boot cadence.
       VR4300 UM §§4.6.5 and 6.3.3. The interior MFC0 words are
       raw Count samples; the cached caller resolves the end halves. */
    mfc0   $t0,$9
    or     $t0,$t0,$zero
    mfc0   $t1,$9
    move   $t2,$zero
    mfc0   $t3,$9
    move   $t4,$zero
    mfc0   $t5,$9
    jr     $ra
     ori   $v0,$zero,DCE_MARK
    .org dce_image+DCE_IMAGE_BYTES
dce_store_old:
    sw     $t0,0($a2)
dce_clock0:
    lw     $t2,16($a1)
dce_clock1:
    lw     $t4,16($a1)
dce_status0:
    lw     $t2,12($a1)
dce_status1:
    lw     $t4,12($a1)
    .set pop

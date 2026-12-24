#include "si_serial_refill.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_serial_refill_image,"a",@progbits
    .balign 32
    .globl ssf_image, ssf_end, ssf_overlap_end, ssf_sites, ssf_overlap_slots

    .macro tags destination
    li      $t0,SSF_CODE + SSF_LINE
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,\destination($a0)
    cache   0x05,0($a1)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,\destination+4($a0)
    cache   0x05,16($a1)
    nop
    nop
    mfc0    $t1,$28
    sw      $t1,\destination+8($a0)
    .endm

/* a0 is an uncached record, a1 is the relative CPU/RCP opening phase. */
ssf_image:
    daddiu  $sp,$sp,-80
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,64($sp)
    sw      $t1,68($sp)
    move    $a3,$a1
    li      $a1,SSF_TARGET
    lw      $a2,SSF_PORT($a0)
    lw      $s0,SSF_ORIGIN($a0)
    lw      $s1,SSF_PRIME($a0)
    lw      $s6,SSF_PAYLOAD($a0)
    lw      $t0,SSF_SETUP($a0)
    lw      $t1,SSF_DIRTY_WORD($a0)

    /* Both target indices start on the victim page. The first victim
       can be dirty and the independent second victim always stays clean. */
    li      $t2,SSF_VICTIM
.Lvictim_first:
    lw      $t3,0($t2)
    lw      $t4,16($t2)
    andi    $t5,$t0,SSF_DIRTY
    beqz    $t5,.Lclean
     nop
    sw      $t1,0($t2)
.Lclean:
    sync
    li      $t2,SSF_CODE
.Lwarm_end:
    addiu   $t3,$t2,SSF_CODE_BYTES
.Lwarm:
    cache   0x14,0($t2)
    addiu   $t2,$t2,32
    bne     $t2,$t3,.Lwarm
     nop
    andi    $t5,$t0,SSF_COLD
    beqz    $t5,.Lwarm_body
     nop
    li      $t2,SSF_CODE + SSF_LINE
    cache   0x10,0($t2)
.Lwarm_body:
    tags    SSF_TAG_BEFORE
    sync

    sru_refresh_poll
    beqz    $v1,.Lreturn
     move   $s2,$t7
    lui     $t9,0xa470
    lw      $s3,16($t9)
    lw      $t8,0($s1)
.Lwait:
    mfc0    $t8,$9
    subu    $t8,$t8,$s2
    sltiu   $t8,$t8,192
    bnez    $t8,.Lwait
     nop

    /* The active and idle slots use the same PC. VR4300 SYNC occupies
       a slot (UM Ch. 16). An independent status sample at the end of
       the register-only spacer witnesses acceptance before timed entry. */
    mfc0    $s4,$9
.Loffer:
    sw      $s6,0($a2)
    .rept 64
    nop
    .endr
.Lstatus_slot:
    nop
    nop
    nop
    nop
    sync
    mfc0    $s5,$9
    move    $t8,$zero
    move    $v1,$zero
    move    $s7,$zero
    li      $t9,SSF_CODE
    addiu   $t9,$t9,.Lrunway-ssf_image+20
    accu_count_phase_jump $s0
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

.Lbefore:
    /* Return the earlier status sample without entering the prepared
       instruction/data lines. The timed cuts leave those slots empty. */
    move    $t3,$t0
    move    $t4,$t1
    move    $t5,$t2
    move    $t0,$zero
    move    $t1,$zero
    b       .Lsave
     move   $t2,$zero

.Lclose:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9
    lui     $t9,0xa480
    mfc0    $t3,$9
    lw      $t4,24($t9)
    mfc0    $t5,$9
.Lsave:
    sw      $k0,SSF_STAMPS($a0)
    sw      $k1,SSF_STAMPS+4($a0)
    sw      $s0,SSF_STAMPS+8($a0)
    sw      $t0,SSF_STAMPS+12($a0)
    sw      $t1,SSF_STAMPS+16($a0)
    sw      $t2,SSF_STAMPS+20($a0)
    sw      $t3,SSF_STATUS($a0)
    sw      $t4,SSF_STATUS+4($a0)
    sw      $t5,SSF_STATUS+8($a0)
    sw      $s7,SSF_VALUES($a0)
    sw      $t8,SSF_VALUES+4($a0)
    sw      $v1,SSF_VALUES+8($a0)
    sw      $v0,SSF_EDGE($a0)
    sw      $s2,SSF_EDGE+4($a0)
    sw      $s4,SSF_OFFER($a0)
    sw      $s5,SSF_OFFER+4($a0)
    lui     $t9,0xa470
    lw      $t0,16($t9)
    sw      $s3,SSF_RI($a0)
    sw      $t0,SSF_RI+4($a0)
    sync
    tags    SSF_TAG_AFTER
.Lreturn:
    lw      $t0,64($sp)
    lw      $t1,68($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     daddiu $sp,$sp,80

    .org ssf_image + SSF_LINE - 48
.Lopen:
    mfc0    $k0,$9
    nop
    nop
    mfc0    $k1,$9
    nop
    nop
    nop
    nop
    mfc0    $s0,$9
.Lprobe:
    nop
    nop
    nop
    /* The cold variants fall through into the invalidated line. The
       mixed variant consumes the LW one word into that same line. */
.Lbody:
    ori     $s7,$zero,SSF_MARK
.Lfirst:
    lw      $t8,0($a1)
.Lconsumer:
    or      $t8,$t8,$zero
.Lfirst_cut:
    b       .Lsecond
     nop
    .org ssf_image + SSF_LINE + 32
.Lsecond:
    lw      $v1,16($a1)
    or      $v1,$v1,$zero
    b       .Lclose
     nop
    .org ssf_image + SSF_CODE_BYTES
ssf_end:
    /* The overlap profile redirects the first cut's existing branch
       here. Enter n clocks before the return branch and delay slot,
       so the measured second LW stays at the original address. */
    .rept 30
    nop
    .endr
.Lresume_pair:
    b       .Lsecond
     nop
    .org ssf_image + SSF_OVERLAP_CODE_BYTES
ssf_overlap_end:
ssf_sites:
    .word .Loffer-ssf_image, .Lprobe-ssf_image, .Lbefore-ssf_image
    .word .Lfirst-ssf_image, .Lfirst_cut-ssf_image, .Lsecond-ssf_image, .Lclose-ssf_image
    .word .Lstatus_slot-ssf_image
ssf_overlap_slots:
    .word .Lvictim_first-ssf_image, .Lwarm_end-ssf_image, .Lconsumer-ssf_image
    .word .Lresume_pair-ssf_image
    /* Warm first-line control, extended warm bound, independent OR. */
    lw      $t3,0($a1)
    addiu   $t3,$t2,SSF_OVERLAP_CODE_BYTES
    or      $t8,$s6,$zero
    .globl ssf_status_read
ssf_status_read:
    lui     $t9,0xa480
    mfc0    $t0,$9
    lw      $t1,24($t9)
    mfc0    $t2,$9
    .set pop

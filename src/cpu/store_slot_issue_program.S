#include "store_slot_issue_layout.h"
#include "cpu/count_phase_gate.inc"

.section .rodata.store_slot_issue,"a",@progbits
.balign 32
.set noreorder
.globl ssi_image, ssi_open, ssi_branch, ssi_store
.globl ssi_fallthrough, ssi_redirect, ssi_jr_address
ssi_image:
    /* a0=sample, a1=guarded Count origin, a2=installed entry, a3=phase. */
    .set offset,0
    .rept SSI_CODE_BYTES / 32
    cache   0x14,offset($a2)
    .set offset,offset+32
    .endr
    sync

    /* Verify both target lines before warming the data. These sample
       stores can displace D-cache lines and belong before the final loads. */
    addiu   $t0,$a2,ssi_fallthrough-ssi_image
    cache   0x04,0($t0)
    nop
    nop
    mfc0    $t0,$28
    addiu   $t1,$a2,ssi_redirect-ssi_image
    cache   0x04,0($t1)
    nop
    nop
    mfc0    $t1,$28
    sw      $t0,40($a0)
    sw      $t1,44($a0)

    addiu   $v1,$a2,SSI_DATA_DELTA
    addiu   $t9,$a2,.Lrunway-ssi_image+20
ssi_jr_address:
    addiu   $t8,$a2,ssi_fallthrough-ssi_image+16
    dli     $a2,SSI_FIRST_VALUE
    dli     $t5,SSI_SECOND_VALUE
    ori     $v0,$zero,SSI_INITIAL_RESULT
    ld      $t3,0($v1)
    ld      $t4,16($v1)
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

.balign 32
.Lopen:
    mfc0    $t0,$9
    move    $a1,$zero
    move    $a3,$zero
    mfc0    $t1,$9
    .rept 4
    nop
    .endr
ssi_open:
    /* The branch and its store slot occupy the last two words of a
       line. Both possible followers begin at the start of a warm line. */
    mfc0    $t2,$9
    .rept 5
    nop
    .endr
ssi_branch:
    nop
ssi_store:
    nop

    .macro ssi_tail start,marker
\start:
    nop                               /* Follower or gap marker. */
    nop                               /* Follower, JR delay slot or NOP. */
    nop                               /* JR delay slot or NOP. */
    move    $a3,$zero                  /* Cleared only if JR fails to skip this word. */
    ori     $t9,$zero,\marker          /* JR lands here. */
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    b       .Lsave
     nop
    .endm

    ssi_tail ssi_fallthrough,SSI_FALLTHROUGH_MARKER
    .balign 32
    ssi_tail ssi_redirect,SSI_REDIRECT_MARKER

.Lsave:
    /* Before any sample stores can displace the D-cache lines, retain
       their tags and the two cached values. SW's neighbor word is part
       of the witness. Nothing reads the data during the timestamp triplets. */
    cache   0x05,0($v1)
    nop
    nop
    mfc0    $a2,$28
    cache   0x05,16($v1)
    nop
    nop
    mfc0    $t8,$28
    ld      $t4,0($v1)
    ld      $t5,16($v1)
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t3,12($a0)
    sw      $t6,16($a0)
    sw      $t7,20($a0)
    sd      $v0,24($a0)
    sd      $t4,32($a0)
    sd      $t5,48($a0)
    sw      $a2,56($a0)
    sw      $t8,60($a0)
    sw      $a1,64($a0)
    sw      $a3,68($a0)
    jr      $ra
     sw     $t9,72($a0)

    .org ssi_image + SSI_CODE_BYTES

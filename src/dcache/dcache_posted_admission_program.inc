#include "dcache_posted_admission_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.108.dense_word,"a",@progbits
    .balign 32
    .globl dpa_image, dpa_predecessor, dpa_slots, dpa_successor, dpa_stores
    .globl dso_prepare_alias, dso_prepare_hit, dso_before_gate, dso_prime
    .macro dpa_tags offset
    cache   0x05,0($s0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\offset($s2)
    cache   0x05,0($s1)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,\offset+4($s2)
    .endm

dpa_image:
    addiu   $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    move    $s0,$a0
    move    $s1,$a3
    move    $s2,$a2
    lw      $s3,DPA_SINK_PTR($s2)
    nop
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,DPA_SAVED_TAG($s2)
    sw      $t1,DPA_SAVED_TAG+4($s2)
    bal     1f
     nop
1:  addiu   $t0,$ra,dpa_image-1b
    addiu   $t1,$t0,DPA_IMAGE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop

    /* Both victims were seeded and invalidated by the caller. Prepare
       the successor first and finish cache setup at the predecessor. */
    lui     $t0,0x2000
    xor     $t0,$s3,$t0
    lw      $t1,0($t0)
    lw      $t1,16($t0)
    li      $t2,0x6f51a2d3
    lw      $t1,16($a1)
    sw      $t2,28($a1)
dso_prepare_alias:
    lw      $t1,0($a1)
    lw      $t3,DPA_DIRTY($s2)
    beqz    $t3,3f
     nop
    sw      $t2,12($a1)
3:  sync
    dpa_tags DPA_TAG
    lui     $t0,0xa440
    lw      $t1,16($t0)
    sw      $t1,DPA_BEAM($s2)

    lui     $s6,0xa470
    lw      $t5,16($s6)
    mfc0    $t8,$9
    ori     $t7,$zero,DPA_RI_LIMIT
    addu    $t8,$t8,$t7
    lui     $t9,1
4:  mfc0    $t2,$9
    lw      $t6,16($s6)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,5f
     and    $t7,$t6,$t9
    bnez    $t7,6f
     nop
5:  subu    $t7,$t3,$t8
    bltz    $t7,4b
     move   $t5,$t6
    b       7f
     nop
6:  sw      $t2,DPA_RI($s2)
    sw      $t3,DPA_RI+4($s2)
7:
dso_before_gate:
    sw      $t6,DPA_RI+8($s2)
    addiu   $t3,$t3,DPA_AGE
.Ldpa_gate:
    lw      $a3,DPA_PHASE($s2)
    li      $a2,0x13579bdf
    bal     8f
     nop
8:  addiu   $t9,$ra,.Ldpa_pad-8b+20
    sync
9:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,9b
     nop
    accu_count_phase_jump
.Ldpa_pad:
    .rept 5
    nop
    .endr
    b       .Ldpa_open
     nop

    /* Preserve the DSV1 posted-window PC. The triplet opens the
       allocating predecessor. Adjacent Count reads on each side of
       the fixed store windows retain the actual half phases. */
    .org dpa_image+DPA_POST_OFFSET-48
.Ldpa_open:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    nop
    nop
    mfc0    $t7,$9
dpa_predecessor:
    sw      $a2,0($s0)
    mfc0    $t8,$9
    mfc0    $t9,$9
dpa_slots:
    /* VR4300 UM §§4.9, 11.3.2 and 12.5.3–4. Buffered dirty
       replacement and uncached SW use the outgoing write buffer.
       Keep seven issue slots and close before the next allocation. */
    .space 4*DPA_STORES,0
    mfc0    $s4,$9
    mfc0    $s5,$9
dpa_successor:
    sw      $a2,0($s1)
    mfc0    $t1,$9
    mfc0    $t2,$9
    sync
    mfc0    $t3,$9

    /* The measured path never writes timestamps to memory. */
    sw      $t5,DPA_STAMP($s2)
    sw      $t6,DPA_STAMP+4($s2)
    sw      $t7,DPA_STAMP+8($s2)
    sw      $t8,DPA_STAMP+12($s2)
    sw      $t9,DPA_STAMP+16($s2)
    sw      $s4,DPA_STAMP+20($s2)
    sw      $s5,DPA_STAMP+24($s2)
    sw      $t1,DPA_STAMP+28($s2)
    sw      $t2,DPA_STAMP+32($s2)
    sw      $t3,DPA_STAMP+36($s2)
    mfc0    $t0,$9
    lw      $t1,16($s6)
    mfc0    $t2,$9
    sw      $t0,DPA_RI+12($s2)
    sw      $t2,DPA_RI+16($s2)
    sw      $t1,DPA_RI+20($s2)
    lui     $t0,0xa440
    lw      $t1,16($t0)
    sw      $t1,DPA_BEAM+4($s2)
    dpa_tags DPA_TAG+8
    lw      $t0,DPA_SAVED_TAG($s2)
    lw      $t1,DPA_SAVED_TAG+4($s2)
    mtc0    $t0,$28
    mtc0    $t1,$29
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    jr      $ra
     addiu  $sp,$sp,64

    /* DSO1 redirects the copied image here after the RI anchor. Both
       row-history arms use this one uncached load PC and the same
       Count gate. The trace stores precede the measured windows. */
dso_prime:
    sw      $t6,DPA_RI+8($s2)
    lw      $t0,DSO_PRIME_PTR($s2)
    mfc0    $t1,$9
    lw      $t2,0($t0)
    xor     $t2,$t2,$zero
    mfc0    $t4,$9
    sw      $t1,DSO_PRIME_TRACE($s2)
    sw      $t4,DSO_PRIME_TRACE+4($s2)
    sw      $t2,DSO_PRIME_TRACE+8($s2)
    b       .Ldpa_gate
     addiu  $t3,$t3,DPA_AGE
    .org dpa_image+DPA_IMAGE_BYTES
dpa_stores:
    .irp offset,0,4,8,12,16,20,24
    sw      $a2,\offset($s3)
    .endr
dso_prepare_hit:
    lw      $t1,0($s0)
    .set pop

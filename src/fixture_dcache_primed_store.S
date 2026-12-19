#include "dcache_primed_store_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.131.primed_store,"a",@progbits
    .balign 32
    .globl isp_image, isp_store, isp_sb, isp_aged, isp_load, isp_train

    .macro isp_tags out
    cache   0x05,0($s1)
    nop
    mfc0    $t0,$28
    sw      $t0,\out($s0)
    cache   0x05,48($s1)
    nop
    mfc0    $t0,$28
    sw      $t0,\out+4($s0)
    cache   0x05,0($s2)
    nop
    mfc0    $t0,$28
    sw      $t0,\out+8($s0)
    .endm

isp_image:
    /* Save all caller state at disjoint uncached scratch addresses. */
    move    $t0,$sp
    addiu   $sp,$a1,-96
    sd      $t0,0($sp)
    sd      $ra,8($sp)
    sd      $s0,16($sp)
    sd      $s1,24($sp)
    sd      $s2,32($sp)
    sd      $s3,40($sp)
    sd      $s4,48($sp)
    sd      $s5,56($sp)
    sd      $s6,64($sp)
    sd      $s7,72($sp)
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,80($sp)
    sw      $t1,84($sp)

    move    $s0,$a0
    li      $s1,(0x80000000 | ISP_TARGET)
    li      $s2,(0x80000000 | ISP_NEXT)
    lw      $s3,ISP_PRIME($s0)
    lw      $s4,ISP_CONTINUATION($s0)
    lui     $s5,0xa470
    lui     $s6,0xa440
    li      $s7,ISP_TARGET_WORD
    lw      $a0,ISP_RESIDENT($s0)
    lw      $a1,ISP_DIRTY($s0)
    cache   0x01,0($s2)
    addiu   $t0,$a0,16*ISP_TRAIN_LINES
    move    $t1,$a0
    li      $t2,ISP_VICTIM_WORD
1:  lw      $t3,0($t1)
    beqz    $a1,2f
     nop
    sw      $t2,12($t1)
2:  addiu   $t1,$t1,16
    bne     $t1,$t0,1b
     nop
    sync
    isp_tags ISP_PRE_TAGS
    lui     $t0,0x2000
    or      $t0,$t0,$a0
    lw      $t1,12($t0)
    sw      $t1,ISP_BACKING_BEFORE($s0)

    /* The complete path, including the aged sled, fits in the I-cache.
       Warm after the last setup operations that can move that path. */
    bal     1f
     nop
1:  addiu   $t0,$ra,isp_image-1b
    addiu   $t1,$t0,ISP_IMAGE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    lw      $a0,ISP_ANCHOR($s0)
    mfc0    $a1,$9
    lw      $t0,16($s6)
    lui     $t6,0x0010
    addu    $t6,$t6,$a1
.Lbeam:
    mfc0    $t1,$9
    lw      $t2,16($s6)
    mfc0    $t3,$9
    subu    $t4,$t3,$t6
    bgez    $t4,.Lbeam_timeout
     addiu  $t4,$t0,2
    bne     $t4,$t2,.Lbeam_next
     nop
    bnez    $a0,.Lfixed
     sltiu  $t4,$t2,128
    bnez    $t4,.Lbeam_next
     sltiu  $t4,$t2,401
    bnez    $t4,.Lbeam_found
     nop
    b       .Lbeam_next
     nop
.Lfixed:
    beq     $a0,$t2,.Lbeam_found
     nop
.Lbeam_next:
    move    $t0,$t2
    b       .Lbeam
     move   $a1,$t1
.Lbeam_found:
    sw      $a1,ISP_BEAM_LO($s0)
    sw      $t3,ISP_BEAM_HI($s0)
    sw      $t0,ISP_PREVIOUS($s0)
    sw      $t2,ISP_BEAM_VALUE($s0)
    addiu   $t6,$t3,(ISP_BANK_POLL_AGE + 5000)
    addiu   $t5,$t3,ISP_BANK_POLL_AGE
1:  mfc0    $t0,$9
    subu    $t1,$t0,$t5
    bltz    $t1,1b
     nop
    lw      $t2,16($s5)
.Lri:
    move    $t3,$t0
    move    $t4,$t2
    mfc0    $t0,$9
    lw      $t2,16($s5)
    mfc0    $t1,$9
    subu    $t7,$t1,$t6
    bgez    $t7,.Lri_timeout
     xor    $t7,$t2,$t4
    sll     $t7,$t7,15
    bgez    $t7,.Lri
     nop
    sw      $t3,ISP_RI_LO($s0)
    sw      $t1,ISP_RI_HI($s0)
    sw      $t4,ISP_RI_OLD($s0)
    sw      $t2,ISP_RI_NEW($s0)
    addiu   $a1,$t1,ISP_LAUNCH_AGE
    li      $a0,(0xa0000000 | ISP_COMMON)
    sync
.Llaunch:
    mfc0    $t0,$9
    subu    $t1,$t0,$a1
    bltz    $t1,.Llaunch
     nop

    /* Register-only from the common page prime through the successor.
       Store-miss read response precedes dirty writeback (VR4300 UM
       §§4.9 and 12.5.3). Keep issue and subsequent demand separate. */
    mfc0    $t0,$9
    lw      $t2,0($a0)
    addu    $t2,$t2,$zero
    mfc0    $t1,$9
    .rept 32
    nop
    .endr
    mfc0    $t3,$9
    lw      $t5,0($s3)
    addu    $t5,$t5,$zero
    mfc0    $t4,$9
    mfc0    $t6,$9
isp_store:
    sw      $s7,0($s1)
    mfc0    $t7,$9
    jr      $s4
     nop

isp_aged:
    .rept ISP_WAIT_SLOTS
    nop
    .endr
isp_load:
    mfc0    $t8,$9
    lw      $v1,0($s2)
    addu    $v1,$v1,$zero
    mfc0    $t9,$9
    b       .Lclose
     nop
isp_train:
    mfc0    $t8,$9
    sw      $s7,16($s1)
    sw      $s7,32($s1)
    sw      $s7,48($s1)
    mfc0    $t9,$9
    move    $v1,$zero
    nop
.Lclose:
    sync
    mfc0    $a3,$9
    lw      $a2,16($s5)
    lw      $a1,16($s6)
    sw      $t0,ISP_COMMON_OPEN($s0)
    sw      $t1,ISP_COMMON_CLOSE($s0)
    sw      $t2,ISP_COMMON_WORD($s0)
    sw      $t3,ISP_PRIME_OPEN($s0)
    sw      $t4,ISP_PRIME_CLOSE($s0)
    sw      $t5,ISP_PRIME_WORD($s0)
    sw      $t6,ISP_STORE_OPEN($s0)
    sw      $t7,ISP_STORE_CLOSE($s0)
    sw      $t8,ISP_NEXT_OPEN($s0)
    sw      $t9,ISP_NEXT_CLOSE($s0)
    sw      $v1,ISP_NEXT_WORD($s0)
    sw      $a3,ISP_SYNC($s0)
    sw      $a2,ISP_RI_END($s0)
    sw      $a1,ISP_BEAM_END($s0)
    isp_tags ISP_POST_TAGS
    /* Sample settled victim backing before cached caller bookkeeping
       can evict any of the three untouched neighboring tags. */
    lw      $t0,ISP_RESIDENT($s0)
    lui     $t1,0x2000
    or      $t0,$t0,$t1
    .irp line,0,1,2,3
    lw      $t1,(12+16*\line)($t0)
    sw      $t1,ISP_BACKING_AFTER+4*\line($s0)
    .endr
    b       .Lreturn
     move   $v0,$zero
.Lbeam_timeout:
    b       .Lreturn
     addiu  $v0,$zero,1
.Lri_timeout:
    addiu   $v0,$zero,2
.Lreturn:
    lw      $t1,80($sp)
    lw      $t2,84($sp)
    mtc0    $t1,$28
    mtc0    $t2,$29
    ld      $t0,0($sp)
    ld      $ra,8($sp)
    ld      $s0,16($sp)
    ld      $s1,24($sp)
    ld      $s2,32($sp)
    ld      $s3,40($sp)
    ld      $s4,48($sp)
    ld      $s5,56($sp)
    ld      $s6,64($sp)
    ld      $s7,72($sp)
    jr      $ra
     move   $sp,$t0
    .org isp_image + ISP_IMAGE_BYTES
isp_sb:
    sb      $s7,0($s1)
    .set pop

#ifdef WVS_SCANLINE
#include "dcache_store_scanline_layout.h"
#else
#include "dcache_word_store_layout.h"
#endif

    .set push
    .set noreorder
#ifdef WVS_SCANLINE
    .section .rodata.accu64.after_scopes.final.107.store_scanline,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.104.word_store,"a",@progbits
#endif
    .balign 32
    .globl wvs_image, wvs_body
wvs_image:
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
    move    $s0,$a0
    move    $s1,$a2
    lui     $s2,0xa440
#ifdef WVS_SCANLINE
    lw      $s3,DELAY($s1)
#else
    addiu   $s3,$zero,WVS_DELAY
#endif
    bal     1f
     nop
1:  addiu   $t0,$ra,wvs_image-1b
    addiu   $s6,$t0,WVS_BODY_OFFSET
    addiu   $s7,$ra,.Lfinish-1b
.Lwarm:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$a3,.Lwarm
     nop
    sync

    /* All three prepared tags occupy the same indices. Dirty arms change
       the last backing word only when the subsequent SW evicts the alias. */
    move    $t0,$a1
    addiu   $t1,$a1,WINDOW_BYTES
.Linvalidate:
    cache   0x01,0($t0)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Linvalidate
     nop
    sync
    move    $t0,$a1
    lw      $t4,WVS_DIRTY($s1)
    li      $t2,VICTIM_TAG
.Lprepare:
    lw      $t3,0($t0)
    beqz    $t4,.Lnext_line
     nop
    sw      $t2,12($t0)
.Lnext_line:
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t1,.Lprepare
     nop
    sync
    addiu   $t1,$s1,WVS_PRE_TAGS
    bal     .Ltags
     move    $t0,$s0
    lui     $t0,0x2000
    addu    $t0,$t0,$a1
    lw      $t1,12($t0)
    lw      $t2,WINDOW_BYTES-4($t0)
    sw      $t1,WVS_PRE_WORDS+0($s1)
    sw      $t2,WVS_PRE_WORDS+4($s1)
#ifdef WVS_SCANLINE
    cache   0x01,SAS_TAIL_OFFSET($s0)
    sync
#endif
    /* End preparation with the same uncached target-page read in every arm. */
    lui     $t0,0x2000
    addu    $t0,$t0,$s0
    lw      $t1,4($t0)
    sw      $t1,WVS_PRIME($s1)

#include "dcache_zero_phase_launch.inc"
#ifdef WVS_SCANLINE
    /* Observe RI and the launch beam ahead of the Count-only gate. */
    addiu   $t9,$t5,-SAS_TAP_LEAD
.Lsample_wait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t9
    bltz    $t4,.Lsample_wait
     nop
    lui     $a2,0xa470
    lw      $t6,16($a2)
    mfc0    $t0,$9
    lw      $t1,16($s2)
    mfc0    $t2,$9
    sw      $t6,SAS_RI_WINDOW($s1)
    sw      $t0,SAS_OPEN_BEAM_LO($s1)
    sw      $t1,SAS_OPEN_BEAM($s1)
    sw      $t2,SAS_OPEN_BEAM_HI($s1)
#endif
.Lawait:
    mfc0    $t4,$9
    subu    $t4,$t4,$t5
    bltz    $t4,.Lawait
     nop
    jr      $s6
     nop

.Lfinish:
#ifdef WVS_SCANLINE
    mfc0    $t5,$28
    mfc0    $t6,$29
    cache   0x05,SAS_TAIL_OFFSET($s0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,SAS_TAIL_TAG($s1)
    mtc0    $t5,$28
    mtc0    $t6,$29
#else
    sw      $t0,WVS_OPEN($s1)
    sw      $t1,WVS_FIRST($s1)
    sw      $t2,WVS_EIGHTH($s1)
    sw      $t3,WVS_LAST_OPEN($s1)
    sw      $t4,WVS_LAST($s1)
    sw      $t5,WVS_BODY_CLOSE($s1)
    sw      $t6,WVS_SYNC($s1)
    lw      $t7,16($s2)
    mfc0    $t8,$9
    sw      $t7,WVS_END_BEAM($s1)
    sw      $t8,WVS_END_COUNT($s1)
#endif
    addiu   $t1,$s1,WVS_POST_TAGS
    bal     .Ltags
     move    $t0,$s0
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
    jr      $ra
     addiu   $sp,$sp,80

.Ltags:
    mfc0    $t5,$28
    mfc0    $t6,$29
    addiu   $t2,$t0,WINDOW_BYTES
1:  cache   0x05,0($t0)
    nop
    nop
    mfc0    $t3,$28
    sw      $t3,0($t1)
    addiu   $t0,$t0,LINE_BYTES
    bne     $t0,$t2,1b
     addiu  $t1,$t1,4
    mtc0    $t5,$28
    mtc0    $t6,$29
    jr      $ra
     nop

    .org wvs_image + WVS_BODY_OFFSET
wvs_body:
    .set pop

#include "dcache_paired_store_layout.h"

    .set push
    .set noreorder
    .section .rodata.accu64.after_scopes.final.130.paired_store,"a",@progbits
    .balign 32
    .globl wps_image, wps_loop, wps_forward
wps_image:
    /* a0 target, a1 prepared alias, a2 uncached sample, a3 uncached
       stack top. A full traversal can replace every D-cache index. */
    move    $t0,$sp
    addiu   $sp,$a3,-80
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
    move    $s0,$a0
    move    $s1,$a1
    move    $s2,$a2
    lw      $s3,WPS_LINES($s2)
    sll     $s3,$s3,4
    sltiu   $t0,$s3,WPS_CACHE_BYTES
    bnez    $t0,1f
     move   $s4,$s3
    addiu   $s4,$zero,WPS_CACHE_BYTES
1:  lui     $s5,0xa440
    bal     2f
     nop
2:  addiu   $t0,$ra,wps_image-2b
    addiu   $t1,$t0,WPS_IMAGE_BYTES
3:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,3b
     nop
    sync

    /* Prepare before the beam gate. Index Load Tag reports the same
       valid PState for clean and dirty lines (VR4300 UM §5.4.8), so
       distinguish them with load-only or marker-store preparation. */
    move    $t0,$s1
    addu    $t1,$s1,$s4
    lw      $a2,WPS_PRE_STATE($s2)
    li      $t3,WPS_VICTIM_WORD
    bnez    $a2,.Ldirty
     nop
.Lclean:
    lw      $t2,0($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Lclean
     nop
    b       .Lprepared
     nop
.Ldirty:
    sw      $t3,12($t0)
    addiu   $t0,$t0,16
    bne     $t0,$t1,.Ldirty
     nop
.Lprepared:
    sync
    move    $a0,$s1
    bal     .Ltags
     move   $a1,$s4
    sw      $v0,WPS_PRE_ERRORS($s2)
    sw      $v1,WPS_PRE_FIRST($s2)
    sw      $t3,WPS_PRE_LAST($s2)
    lui     $t0,0x2000
    or      $t0,$t0,$s0
    lw      $t1,4($t0)
    sw      $t1,WPS_PRIME($s2)
    lw      $a3,WPS_WITNESS($s2)

    lw      $s6,WPS_AGE($s2)
    lw      $s7,WPS_ANCHOR($s2)
    lw      $t7,16($s5)
    mfc0    $t5,$9
    lui     $t4,0x0010
    addu    $t4,$t4,$t5
.Lbeam:
    mfc0    $t0,$9
    lw      $t1,16($s5)
    mfc0    $t2,$9
    sltiu   $t3,$t1,128
    bnez    $t3,.Lnext
     sltiu  $t3,$t1,401
    beqz    $t3,.Lnext
     addiu  $t3,$t7,2
    bne     $t1,$t3,.Lnext
     nop
    beqz    $s7,.Ledge
     nop
    beq     $t1,$s7,.Ledge
     nop
.Lnext:
    subu    $t3,$t2,$t4
    bgez    $t3,.Lfailure
     move   $t7,$t1
    b       .Lbeam
     move   $t5,$t0
.Ledge:
    addu    $t4,$t2,$s6
    move    $s6,$t5
    move    $s7,$t2
    move    $t8,$t7
    move    $t9,$t1
    addiu   $a0,$s0,-8
    addu    $a1,$a0,$s3
    li      $a2,WPS_WRITE_WORD
.Lgate:
    mfc0    $t0,$9
    subu    $t1,$t0,$t4
    bltz    $t1,.Lgate
     nop

    /* Count ticks at half the CPU clock (VR4300 UM §6.3.3).
       SW occupies slots 5 and 7 of both seven-slot iterations. */
    mfc0    $t0,$9
wps_loop:
    addiu   $a0,$a0,8
    nop
    nop
    nop
    sw      $a2,4($a0)
    bne     $a0,$a1,wps_loop
     sw     $a2,0($a0)
    mfc0    $t1,$9
    sync
    mfc0    $t2,$9
    lw      $t3,0($a3)
    move    $t3,$t3
    mfc0    $t4,$9
    mfc0    $t5,$9
    lw      $t6,16($s5)
    mfc0    $t7,$9
    sw      $t8,WPS_PREVIOUS($s2)
    sw      $t9,WPS_BEAM($s2)
    sw      $s6,WPS_EDGE_LO($s2)
    sw      $s7,WPS_EDGE_HI($s2)
    sw      $t0,WPS_OPEN($s2)
    sw      $t1,WPS_CLOSE($s2)
    sw      $t2,WPS_SYNC($s2)
    sw      $t3,WPS_WORD($s2)
    sw      $t4,WPS_ORDERED($s2)
    sw      $t5,WPS_END_LO($s2)
    sw      $t6,WPS_END_BEAM($s2)
    sw      $t7,WPS_END_HI($s2)

    /* Record two resident backing words before returning to cached C. */
    subu    $a0,$a1,$s4
    addiu   $a0,$a0,8
    lui     $t0,0x2000
    or      $t1,$a0,$t0
    or      $t2,$a1,$t0
    lw      $t1,0($t1)
    lw      $t2,4($t2)
    sw      $t1,WPS_RETAIN_LO($s2)
    sw      $t2,WPS_RETAIN_HI($s2)
    bal     .Ltags
     move   $a1,$s4
    sw      $v0,WPS_POST_ERRORS($s2)
    sw      $v1,WPS_POST_FIRST($s2)
    sw      $t3,WPS_POST_LAST($s2)
    b       .Lreturn
     move   $v0,$zero
.Lfailure:
    addiu   $v0,$zero,1
.Lreturn:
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

.Ltags:
    mfc0    $t6,$28
    mfc0    $t7,$29
    addu    $t1,$a0,$a1
    move    $v0,$zero
    move    $v1,$zero
    lui     $t4,0x01ff
    ori     $t4,$t4,0xff00
    addiu   $t5,$zero,-64
1:  cache   0x05,0($a0)
    srl     $t2,$a0,4
    and     $t2,$t2,$t4
    mfc0    $t3,$28
    ori     $t2,$t2,WPS_VALID_TAG
    bnez    $v1,2f
     and    $t8,$t3,$t5
    move    $v1,$t3
2:  xor     $t8,$t8,$t2
    sltu    $t8,$zero,$t8
    addu    $v0,$v0,$t8
    addiu   $a0,$a0,16
    bne     $a0,$t1,1b
     nop
    mtc0    $t6,$28
    mtc0    $t7,$29
    jr      $ra
     nop
    .org wps_image + WPS_IMAGE_BYTES

/* Forward order replaces only the two store words in the installed loop. */
wps_forward:
    sw      $a2,0($a0)
    sw      $a2,4($a0)
    .set pop

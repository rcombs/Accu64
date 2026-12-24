#include "icache_vi_compare_layout.h"
#include "icache_pair_body.inc"
#include "vi/vi_compare_edge.inc"
#include "vi/vi_ri_cutoff_layout.h"

#ifdef IVC_DATA
    .section .rodata.accu64.after_scopes.final.107.icache_vi_data,"a",@progbits
#else
    .section .rodata.accu64.after_scopes.final.106.icache_vi_compare,"a",@progbits
#endif
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl ivc_image, ivc_open, ivc_pair, ivc_close, ivc_read, ivc_read_ops
ivc_image:
    b       .Lsetup
     nop

#ifndef IVC_DATA
    /* These are the byte offsets used by the original far ICL1 runner. */
    .org ivc_image + 0x100 - 12
.Lpair_lead:
    mfc0    $s2,$9
    nop
    nop
    accu_icache_pair ivc_open,ivc_pair,ivc_close
    nop
    nop
    mfc0    $s3,$9
    b       .Lpublish
     move   $t8,$zero
#endif

    .org ivc_image + 0x150
.Lobserver_lead:
    mfc0    $s2,$9
    nop
    nop
    mfc0    $t0,$9
ivc_read:
    mfc0    $t3,$13
    move    $t8,$t3
    mfc0    $t2,$9
    nop
    nop
    mfc0    $s3,$9
    b       .Lpublish
     nop

.Lsetup:
    /* Fixed workspace and stack. Read all untimed inputs before
       acquiring the VI anchor. a2/a3 initially hold the helper PCs. */
    move    $t0,$sp
#ifdef IVC_DATA
    addiu   $sp,$a0,IVC_STACK_TOP-96
#else
    addiu   $sp,$a0,IVC_STACK_TOP-80
#endif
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
#ifdef IVC_DATA
    mfc0    $t0,$28
    mfc0    $t1,$29
    sw      $t0,80($sp)
    sw      $t1,84($sp)
#endif
    move    $s0,$a0
    move    $s1,$a1
    move    $a0,$a2
    move    $a1,$a3
    lw      $s6,IVC_ARM($s0)
    bal     .Lbase
     lui    $s4,0xa440
.Lbase:
    addiu   $a2,$ra,ivc_image-.Lbase
    move    $t0,$a2
    addiu   $t1,$a2,IVC_CODE_HOLE
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    addiu   $t0,$a2,IVC_CODE_RESUME
    addiu   $t1,$a2,IVC_CODE_BYTES
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    /* The preceding packet row can evict any of the live D-cache
       lines. Load them after C returns and before the final I-fills.
       The stores at the beam anchor and RI witness now hit. */
    .irp    offset,0,16,32,48,64,80
    lw      $t0,\offset($s0)
    .endr
#ifdef IVC_DATA
    /* Establish a clean resident copy before sampling any VI or RI edge.
       VR4300 UM §§5.4.3–4 and 11.3.2 describe the clean fill and bypass. */
    li      $t5,IVD_DATA
    lw      $t0,0($t5)
    beqz    $s6,7f
     nop
    cache   0x11,0($t5)
7:  bal     .Ltags
     addiu  $a3,$s0,IVC_TAG_BEFORE
    addiu   $s7,$a2,.Lobserver_lead-ivc_image
#else
    /* On the alias arm filling A evicts B. On the disjoint arm both
       fills remain resident. The poll and launch do no more I-fills. */
    cache   0x14,0($a1)
    cache   0x14,0($a0)
    sync
    bal     .Ltags
     addiu  $a3,$s0,IVC_TAG_BEFORE

    sltiu   $t0,$s6,IVC_CAUSE
    bnez    $t0,3f
     addiu  $s7,$a2,.Lpair_lead-ivc_image
    addiu   $s7,$a2,.Lobserver_lead-ivc_image
#endif
3:  bal     .Ledge
     addiu  $v1,$zero,IVC_COMPARE_LINE-2
    beqz    $v0,.Ldone
     nop
    sw      $t2,IVC_ANCHOR+0($s0)
    sw      $t3,IVC_ANCHOR+4($s0)
    sw      $t4,IVC_ANCHOR+8($s0)
    sw      $t7,IVC_ANCHOR+12($s0)
    subu    $t0,$t7,$t4
    srl     $t0,$t0,1
    addu    $t0,$t0,$t4
    addiu   $t0,$t0,BSC_LINE_PERIOD
    sra     $s5,$s1,1
    addu    $s5,$s5,$t0
    andi    $s6,$s1,1
    sw      $s5,IVC_GATE($s0)
    addiu   $t1,$s5,-384
    lui     $s1,0xa470
4:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,4b
     nop
    lw      $t0,16($s1)
    sw      $t0,IVC_RI_BEFORE($s0)
#ifdef IVC_DATA
    /* With RI already sampled, prime the physical page through KSEG1.
       Only warmed trace stores, register operations, and cached code
       follow until the common load/read PC. */
    addiu   $t1,$s5,-IVD_PRIME_LEAD
8:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,8b
     nop
    mfc0    $t0,$9
    lw      $t1,0($a1)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $t0,IVC_RETURN_A($s0)
    sw      $t2,IVC_RETURN_B($s0)
    sw      $t1,IVC_TAG_BEFORE+4($s0)
#endif

    /* BSC1's Count-half gate. Both entry points stamp OPEN three CPU
       clocks after their lead. The fixed path from the second phase
       read through the sled exit to OPEN takes 21 CPU clocks. */
    addiu   $t5,$s5,-20
    addiu   $t9,$a2,.Lsled_exit-ivc_image
    addiu   $v0,$zero,0
    addiu   $v1,$zero,0
    addiu   $t6,$zero,1
5:  mfc0    $t0,$9
    subu    $t0,$t0,$t5
    bltz    $t0,5b
     ori    $t7,$zero,2
    mfc0    $t2,$9
    nop
    nop
    mfc0    $t3,$9
    nop
    nop
    subu    $t2,$t3,$t2
    subu    $t2,$t7,$t2
    subu    $t4,$s5,$t3
    sll     $t4,$t4,1
    addu    $t4,$t4,$s6
    subu    $t4,$t4,$t2
    addiu   $t4,$t4,-21
    sltiu   $t0,$t4,37
    beqz    $t0,.Ldone
     sll    $t4,$t4,2
    subu    $t9,$t9,$t4
    jr      $t9
     nop
    .rept 36
    nop
    .endr
.Lsled_exit:
    jr      $s7
     nop

    /* Neither the code nor the warm loop touches the two lines at A's
       index. The end of the image precedes the relocated B index. */
    .org ivc_image + IVC_CODE_HOLE
    .org ivc_image + IVC_CODE_RESUME
.Lpublish:
    sw      $s2,IVC_PRE_OPEN($s0)
    sw      $t0,IVC_OPEN($s0)
    sw      $t2,IVC_CLOSE($s0)
    sw      $s3,IVC_POST_CLOSE($s0)
    sw      $t8,IVC_VALUE($s0)
#ifndef IVC_DATA
    sw      $v0,IVC_RETURN_A($s0)
    sw      $v1,IVC_RETURN_B($s0)
#endif
    bal     .Ltags
     addiu  $a3,$s0,IVC_TAG_AFTER
    addiu   $t1,$s5,384
6:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,6b
     nop
    lw      $t0,16($s1)
    sw      $t0,IVC_RI_AFTER($s0)
    bal     .Ledge
     addiu  $v1,$zero,IVC_COMPARE_LINE+2
    beqz    $v0,.Ldone
     nop
    sw      $t2,IVC_FOLLOW+0($s0)
    sw      $t3,IVC_FOLLOW+4($s0)
    sw      $t4,IVC_FOLLOW+8($s0)
    sw      $t7,IVC_FOLLOW+12($s0)
    sw      $v0,IVC_COMPLETE($s0)
.Ldone:
#ifdef IVC_DATA
    lw      $t0,80($sp)
    lw      $t1,84($sp)
    mtc0    $t0,$28
    mtc0    $t1,$29
#endif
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
#ifdef IVC_DATA
    li      $t5,IVD_DATA
    cache   0x05,0($t5)
    nop
    nop
    mfc0    $t6,$28
    jr      $ra
     sw     $t6,0($a3)
#else
    mfc0    $t5,$28
    cache   0x04,0($a0)
    nop
    nop
    mfc0    $t6,$28
    cache   0x04,0($a1)
    sw      $t6,0($a3)
    nop
    mfc0    $t6,$28
    mtc0    $t5,$28
    jr      $ra
     sw     $t6,4($a3)
#endif

.Ledge:
    accu_vi_compare_edge $v1

    .org ivc_image + IVC_CODE_BYTES
ivc_read_ops:
    mfc0    $t3,$13
    lw      $t3,16($s4)
#ifdef IVC_DATA
    lw      $t3,0($a0)
#endif
    .set pop

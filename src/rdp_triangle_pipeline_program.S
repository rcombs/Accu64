#include "rdp_triangle_pipeline_layout.h"
#include "rdp_cache_pressure_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.84.triangle_pipeline_image,"a",@progbits
    .balign 32
    .globl accu_triangle_pipeline_image
accu_triangle_pipeline_image:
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
    sd      $fp,72($sp)
    or      $s0,$a0,$zero
    bgezal  $zero,1f
     nop
1:  addiu   $t0,$ra,.Lhot-1b
    addiu   $t1,$ra,.Lhot_end-1b
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    sltu    $t2,$t0,$t1
    bnez    $t2,2b
     nop

    .balign 32
.Lhot:
    lui     $s1,0xa440
    lui     $s2,0xa410
    lw      $s3,TP_PORT($s0)
    lw      $s4,TP_MASK($s0)
    addiu   $s5,$s0,TP_TARGET
    addiu   $s6,$s0,TP_RESULTS
    lw      $s7,TP_TARGETS($s0)
    /* Preload every data line used by the sampler. */
    move    $t0,$s0
    addiu   $t1,$s0,TP_LIVE_BYTES
1:  lw      $t2,0($t0)
    addiu   $t0,$t0,16
    sltu    $t2,$t0,$t1
    bnez    $t2,1b
     nop

    mfc0    $a0,$9
    lw      $t2,16($s1)
    move    $t9,$a0
    ori     $t6,$zero,PRESS_BEAM-2
    ori     $t7,$zero,PRESS_BEAM
    li      $t8,TP_LIMIT
.Lline:
    mfc0    $t0,$9
    lw      $t3,16($s1)
    mfc0    $t1,$9
    andi    $t4,$t2,0x3fe
    xor     $t4,$t4,$t6
    andi    $t5,$t3,0x3fe
    xor     $t5,$t5,$t7
    or      $t4,$t4,$t5
    beqz    $t4,.Lbeam
     subu   $t4,$t1,$a0
    sltu    $t4,$t4,$t8
    beqz    $t4,.Lreturn
     move   $t2,$t3
    b       .Lline
     move   $t9,$t0
.Lbeam:
    sw      $t2,TP_EDGE($s0)
    sw      $t3,TP_EDGE+4($s0)
    sw      $t9,TP_EDGE+8($s0)
    sw      $t1,TP_EDGE+12($s0)
    addiu   $a0,$t1,PRESS_LAUNCH
    lw      $t2,TP_ARM($s0)
    lw      $t3,TP_END($s0)
    sw      $t2,0($s2)
    sync
1:  mfc0    $t0,$9
    subu    $t1,$t0,$a0
    bltz    $t1,1b
     nop
    mfc0    $t0,$9
    sw      $t3,4($s2)
    sync
    mfc0    $t1,$9
    sw      $t0,TP_OFFER($s0)
    sw      $t1,TP_OFFER+4($s0)
    addiu   $a0,$t1,TP_STEP
    addu    $fp,$t1,$t8
    or      $a1,$zero,$zero
    or      $a2,$zero,$zero
    or      $a3,$zero,$zero
    or      $v0,$zero,$zero
    or      $v1,$zero,$zero
    lw      $t5,0($s5)

    .balign 32
.Lwait:
    mfc0    $t0,$9
    subu    $t1,$t0,$a0
    bltz    $t1,.Lwait
     nop
    mfc0    $t1,$9
    lw      $t3,0($s3)
    mfc0    $t2,$9
    and     $t4,$t3,$s4
    bnez    $v0,.Lcompare
     addiu  $v0,$v0,1
    sw      $t1,TP_FIRST($s0)
    sw      $t2,TP_FIRST+4($s0)
    sw      $t3,TP_FIRST+8($s0)
.Lcompare:
    sltu    $t6,$t4,$t5
    bnez    $t6,.Ladvance
     nop
    /* A fast cursor can cross several landmarks in one aperture. Keep
       the same prior and current reads for each of those crossings. */
    sw      $a1,0($s6)
    sw      $a2,4($s6)
    sw      $a3,8($s6)
    sw      $t1,12($s6)
    sw      $t2,16($s6)
    sw      $t3,20($s6)
    sw      $a0,24($s6)
    sw      $t5,28($s6)
    addiu   $s6,$s6,TP_RESULT_BYTES
    addiu   $s5,$s5,4
    addiu   $v1,$v1,1
    beq     $v1,$s7,.Lfinish
     nop
    b       .Lcompare
     lw     $t5,0($s5)
.Ladvance:
    move    $a1,$t1
    move    $a2,$t2
    move    $a3,$t3
    subu    $t6,$t2,$fp
    bltz    $t6,.Lwait
     addiu  $a0,$a0,TP_STEP
.Lfinish:
    mfc0    $t0,$9
    lw      $t1,16($s1)
    mfc0    $t2,$9
    sw      $t0,TP_BEAM_END($s0)
    sw      $t1,TP_BEAM_END+4($s0)
    sw      $t2,TP_BEAM_END+8($s0)
    lw      $t0,4($s2)
    lw      $t1,12($s2)
    mfc0    $t2,$9
    sw      $t0,TP_DPC_END($s0)
    sw      $t1,TP_DPC_END+4($s0)
    sw      $t2,TP_DPC_END+8($s0)
    sw      $v0,TP_POLLS($s0)
    sw      $v1,TP_SEEN($s0)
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
    ld      $fp,72($sp)
    jr      $ra
     addiu  $sp,$sp,80
    .balign 32
.Lhot_end:
    .space TP_CODE_BYTES-(.-accu_triangle_pipeline_image)
    .size accu_triangle_pipeline_image,.-accu_triangle_pipeline_image
    .set pop

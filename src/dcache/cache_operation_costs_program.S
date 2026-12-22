#include "cache_operation_costs_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cache_operation_costs,"a",@progbits
    .balign 32
    .globl cot_image,cot_image_end
cot_image:
    /* Enter via the uncached alias. The complete image, including all
       preparation, phase selection, observations and return, is copied.
       Refill after entry so arbitrary caller code cannot evict the target. */
    move    $a3,$a2
    move    $a2,$a0
    move    $t8,$a1
    li      $t0,ACCU_SCRATCH_BASE+COT_CODE_OFFSET
    addiu   $t1,$t0,COT_CODE_BYTES
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    li      $t0,ACCU_SCRATCH_BASE+COT_CODE_OFFSET+COT_WARM
    jr      $t0
     nop

    .org cot_image+COT_WARM
    li      $a0,ACCU_SCRATCH_BASE+COT_TARGET_OFFSET
    addiu   $a1,$a0,32
    cache   0x01,0($a0)
    cache   0x01,0($a1)
    /* Reset backing per arm, including reciprocal-order visits after CDE.
       This happens inside the image, before any cache preparation. */
    lui     $t0,0x2000
    or      $t1,$a0,$t0
    li      $t0,0x789abcde
    sw      $t0,0($t1)
    sw      $t0,32($t1)
    sync
    andi    $t0,$t8,1
    bnez    $t0,.Lcot_instruction
     nop
    lw      $t0,0($a0)
    lw      $t1,0($a1)
    addiu   $t0,$t8,-4
    beqz    $t0,.Lcot_invalid_data
     nop
    beqz    $t8,.Lcot_prepared
     nop
    /* CDE throughput uses already matching dirty lines, so the timed
       operation cannot generate memory traffic or observe RCP phase. */
    sw      $zero,0($a0)
    sw      $zero,0($a1)
    nop
    nop
    b       .Lcot_prepared
     nop
.Lcot_invalid_data:
    /* Real fills establish clean hidden state before invalidation. No
       manufactured tag can retain a dirty victim or name foreign RAM. */
    cache   0x11,0($a0)
    cache   0x11,0($a1)
    b       .Lcot_prepared
     nop
.Lcot_instruction:
    cache   0x00,0($a0)
    cache   0x00,0($a1)
    addiu   $t0,$t8,-3
    bnez    $t0,.Lcot_fill
     nop
    /* Known invalid physical tags make the Hit Writeback miss stable. */
    li      $t0,((ACCU_SCRATCH_BASE+COT_TARGET_OFFSET)&0x1ffff000)>>4
    mtc0    $t0,$28
    .rept 8
    nop
    .endr
    cache   0x08,0($a0)
    cache   0x08,0($a1)
    b       .Lcot_prepared
     nop
.Lcot_fill:
    cache   0x14,0($a0)
    cache   0x14,0($a1)

    /* Tag observations are outside the Count bracket. One intervening
       instruction suffices for Index Load Tag -> MFC0 (Table 19-1 note b). */
    .macro cot_tag operand,output
    andi    $t0,$t8,1
    bnez    $t0,1f
     nop
    cache   0x05,0(\operand)
    b       2f
     nop
1:  cache   0x04,0(\operand)
2:  nop
    nop
    mfc0    $t0,$28
    nop
    nop
    sw      $t0,\output($a2)
    .endm
.Lcot_prepared:
    cot_tag $a0,COT_PRE
    cot_tag $a1,COT_PRE+4
    li      $t0,COT_SENTINEL
    mtc0    $t0,$28
    .rept 8
    nop
    .endr
    move    $v1,$zero
    mfc0    $v0,$9
    nop
    nop
    sw      $v0,COT_ORIGIN($a2)
    sync                            /* No posted observation enters the bracket. */
    li      $t9,ACCU_SCRATCH_BASE+COT_CODE_OFFSET+COT_PAD+20
    accu_count_phase_jump $v0

    .org cot_image+COT_PAD
    .rept 5
    nop
    .endr
    b       .Lcot_open
     nop
    .org cot_image+COT_OPEN
.Lcot_open:
    /* UM 6.3.3: Count is half PClock. Recover both endpoint halves
       using the established 3/5 and 3/3 Count triplets. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t2,$9
    .org cot_image+COT_BODY
    /* C patches only these 64 same-PC slots. Throughput alternates two
       independent indices. Latency uses CACHE, gap, MFC0, NOP, dependent OR. */
    .rept 64
    nop
    .endr
    .org cot_image+COT_CLOSE
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    mfc0    $t5,$9
    nop
    nop
    sw      $t0,COT_STAMP+0($a2)
    sw      $t1,COT_STAMP+4($a2)
    sw      $t2,COT_STAMP+8($a2)
    sw      $t3,COT_STAMP+12($a2)
    sw      $t4,COT_STAMP+16($a2)
    sw      $t5,COT_STAMP+20($a2)
    sw      $v1,COT_CONSUMED($a2)
    mfc0    $t0,$28
    nop
    nop
    sw      $t0,COT_FINAL_TAG($a2)
    cot_tag $a0,COT_POST
    cot_tag $a1,COT_POST+4
    cache   0x01,0($a0)
    cache   0x01,0($a1)
    cache   0x00,0($a0)
    cache   0x00,0($a1)
    sync
    lui     $t0,0x2000
    or      $t1,$a0,$t0
    lw      $t2,0($t1)
    lw      $t3,32($t1)
    sw      $t2,COT_BACKING($a2)
    sw      $t3,COT_BACKING+4($a2)
    li      $t0,COT_DONE
    sw      $t0,COT_RETURNED($a2)
    jr      $ra
     nop
    .org cot_image+COT_CODE_BYTES
cot_image_end:
    .set pop

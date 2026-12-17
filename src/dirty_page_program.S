#include "dirty_page_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.dirty_page_image,"a",@progbits
    .balign 32
    .globl dph_image, dph_trace, dph_trace_end

    .macro dtag off,result
    cache   0x05,\off($a0)
    nop
    nop
    mfc0    $t6,$28
    sw      $t6,\result($a1)
    .endm

    .macro tags instruction,data
    li      $t3,DPH_CODE+DPH_FIRST_I_LINE
    addiu   $t4,$t3,32*DPH_I_LINES
    addiu   $t5,$a1,\instruction
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    dtag    0,\data
    dtag    DPH_SECOND_STEP,\data+4
    dtag    DPH_THIRD_STEP,\data+8
    .endm

    /* Reduce an unsigned Count modulo three by folding even-sized groups. */
    .macro fold shift,mask
    srl     $t4,$t7,\shift
    andi    $t7,$t7,\mask
    addu    $t7,$t7,$t4
    .endm

    .macro reduce modulus
    sltiu   $t3,$t7,\modulus
    addiu   $t3,$t3,-1
    andi    $t3,$t3,\modulus
    subu    $t7,$t7,$t3
    .endm

dph_image:
    sd      $s0,DPH_SAVED_REGS($a1)
    sd      $s1,DPH_SAVED_REGS+8($a1)
    sd      $s2,DPH_SAVED_REGS+16($a1)
    sd      $s3,DPH_SAVED_REGS+24($a1)
    mfc0    $t8,$28
    mfc0    $t9,$29
    sw      $t8,DPH_SAVED_TAG($a1)
    sw      $t9,DPH_SAVED_TAG+4($a1)
    li      $t3,DPH_CODE
    addiu   $t4,$t3,DPH_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    lw      $t5,DPH_DIRTY($a1)
    addiu   $t3,$a0,0x2000
    li      $t4,DPH_SECOND_VICTIM
    lw      $t0,0($t3)
    lw      $t1,0($t4)
    lw      $t2,DPH_THIRD_STEP($a0)
    cache   0x11,DPH_THIRD_STEP($a0)
    andi    $t2,$t5,1
    beqz    $t2,2f
     lui    $t0,DPH_DIRTY_FIRST >> 16
    ori     $t0,$t0,DPH_DIRTY_FIRST & 0xffff
    sw      $t0,0($t3)
2:  andi    $t2,$t5,2
    beqz    $t2,3f
     lui    $t1,DPH_DIRTY_SECOND >> 16
    ori     $t1,$t1,DPH_DIRTY_SECOND & 0xffff
    sw      $t1,0($t4)
3:  sync
    tags    DPH_IPRE,DPH_DPRE
    lui     $t3,0xa440
    lui     $t9,0xa470
    lw      $t4,16($t3)
    lw      $t5,16($t9)
    sw      $t4,DPH_BEAM($a1)
    sw      $t5,DPH_RI($a1)
    sync

    /* Witness a fresh RI bank edge. No MMIO or data stores after priming
       and before the measured operations. A static bank still yields raw
       intervals, with the failed anchor recorded separately. */
    lui     $t3,1
    ori     $t2,$zero,2048
    move    $s0,$zero
    move    $s2,$zero
4:  mfc0    $t6,$9
    lw      $t4,16($t9)
    and     $t4,$t4,$t3
    mfc0    $s1,$9
    bnez    $t4,5f
     addiu  $t2,$t2,-1
    move    $s0,$t6
    ori     $s2,$zero,1
    b       6f
     nop
5:  bnez    $s2,7f
     nop
6:  bnez    $t2,4b
     nop
    move    $s0,$s1
    move    $s2,$zero
7:  lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $s3,DPH_PRIME_STEP($t3)
    mfc0    $t6,$9
8:  subu    $t6,$t6,$s1
    sltiu   $t6,$t6,DPH_EDGE_AGE
    bnez    $t6,8b
     mfc0   $t6,$9

    li      $t0,DPH_UNUSED
    move    $t1,$t0
    move    $t2,$t0
    li      $t9,DPH_CODE+DPH_PAD_OFF+20
    /* The two Count reads are three CPU clocks apart. Compute the phase
       of the second read and select 0..5 further clocks. The fixed path
       from that read to the final opening read spans 54 clocks. */
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    subu    $t6,$t7,$t6
    ori     $t3,$zero,2
    subu    $t6,$t3,$t6
    fold    16,0xffff
    fold    8,0xff
    fold    4,0xf
    fold    2,3
    fold    2,3
    fold    2,3
    reduce  3
    sll     $t7,$t7,1
    addu    $t7,$t7,$t6
    subu    $t7,$a3,$t7
    addiu   $t7,$t7,6
    reduce  6
    reduce  6
    sll     $t7,$t7,2
    subu    $t9,$t9,$t7
    jr      $t9
     nop

    .org dph_image + DPH_PAD_OFF
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org dph_image + DPH_OPEN_OFF
.Lopen:
    mfc0    $t3,$9
    nop
    nop
    mfc0    $t4,$9
    nop
    nop
    nop
    nop
    mfc0    $t5,$9
    nop
    /* §4.9 separates dirty writeback from the requested data return.
       No dependency or Count access occupies the programmed NOP gap. */
    lw      $t0,0($a0)
    .org dph_image + DPH_SAVE_OFF
    sw      $t3,DPH_STAMP($a1)
    sw      $t4,DPH_STAMP+4($a1)
    sw      $t5,DPH_STAMP+8($a1)
    sw      $t6,DPH_STAMP+12($a1)
    sw      $t7,DPH_STAMP+16($a1)
    sw      $t8,DPH_STAMP+20($a1)
    sw      $v0,DPH_TAIL($a1)
    sw      $v1,DPH_TAIL+4($a1)
    sw      $a3,DPH_ORDERED($a1)
    sw      $s0,DPH_EDGE($a1)
    sw      $s1,DPH_EDGE+4($a1)
    sw      $s2,DPH_ANCHORED($a1)
    sw      $s3,DPH_PRIME($a1)
    sw      $t0,DPH_VALUE($a1)
    sw      $t1,DPH_VALUE+4($a1)
    sw      $t2,DPH_VALUE+8($a1)
    lui     $t3,0xa440
    lui     $t9,0xa470
    lw      $t4,16($t3)
    lw      $t5,16($t9)
    sw      $t4,DPH_BEAM+4($a1)
    sw      $t5,DPH_RI+4($a1)
    tags    DPH_IPOST,DPH_DPOST
    lw      $t8,DPH_SAVED_TAG($a1)
    lw      $t9,DPH_SAVED_TAG+4($a1)
    mtc0    $t8,$28
    mtc0    $t9,$29
    /* Read the backing words before the C report can evict the still
       resident second victim in the prefix-only arm. */
    lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $t4,0x2000($t3)
    li      $t3,DPH_SECOND_VICTIM+0x20000000
    lw      $t5,0($t3)
    sw      $t4,DPH_BACKING($a1)
    sw      $t5,DPH_BACKING+4($a1)
    ld      $s0,DPH_SAVED_REGS($a1)
    ld      $s1,DPH_SAVED_REGS+8($a1)
    ld      $s2,DPH_SAVED_REGS+16($a1)
    ld      $s3,DPH_SAVED_REGS+24($a1)
    jr      $ra
     nop
    .org dph_image + DPH_CODE_BYTES

dph_trace:
    lw      $t1,0($a2)
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    nop
    lw      $t2,DPH_THIRD_STEP($a0)
    mfc0    $v0,$9
    nop
    nop
    mfc0    $v1,$9
    sync
    mfc0    $a3,$9
dph_trace_end:
    .if (. - dph_trace) != DPH_TRACE_WORDS * 4
    .error "dirty-page trace size"
    .endif
    .set pop

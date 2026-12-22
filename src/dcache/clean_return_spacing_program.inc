#include "clean_return_spacing_layout.h"

    .set push
    .set noreorder
    .set noat
    .section .rodata.load_store_spacing_image,"a",@progbits

    .macro crs_wait target
1:  mfc0    $t3,$9
    nop
    subu    $t3,$t3,\target
    bltz    $t3,1b
     nop
    .endm

    .macro crs_dtags offset
    addiu   $t3,$a0,0
    addiu   $t4,$a1,\offset
    addiu   $t5,$t3,48
1:  cache   0x05,0($t3)
    addiu   $t3,$t3,16
    nop
    mfc0    $t6,$28
    nop
    nop
    sw      $t6,0($t4)
    bne     $t3,$t5,1b
     addiu  $t4,$t4,4
    .endm

    .macro crs_itags offset, warm=0
    li      $t3,LRS_CODE
    addiu   $t4,$t3,CRS_CODE_BYTES
    li      $t0,0x0fffffc0
    li      $t1,((LRS_CODE & 0x1ffff000) >> 4) | 0x80
    move    $t5,$zero
1:  cache   0x04,0($t3)
    nop
    nop
    mfc0    $t6,$28
    nop
    nop
    and     $t6,$t6,$t0
    xor     $t6,$t6,$t1
    .if \warm
    beqz    $t6,2f
     nop
    cache   0x14,0($t3)
2:
    .else
    sltu    $t6,$zero,$t6
    addu    $t5,$t5,$t6
    .endif
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    .if !\warm
    sw      $t5,\offset($a1)
    .endif
    .endm

    .balign 32
    .globl crs_image,crs_end,crs_gap_load
crs_image:
    .irp reg,0,1,2,3,4,5,6,7
    sd      $s\reg,CRS_SAVE_REGS+8*\reg($a1)
    .endr
    sd      $fp,CRS_SAVE_REGS+64($a1)
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,CRS_SAVE_TAG($a1)
    sw      $t7,CRS_SAVE_TAG+4($a1)
    crs_itags CRS_IPRE,1

    /* VR4300 §11.2.2–3 use VA[12:4] for 16-byte D-cache lines.
       Seed both possible demand indices with clean different tags. */
    li      $t3,CRS_SEED
    lw      $t4,0($t3)
    lw      $t4,16($t3)
    lw      $t4,32($a0)
    crs_dtags CRS_DPRE
    crs_itags CRS_IPRE
    lw      $v1,CRS_TARGET($a1)
    lw      $s4,CRS_SECOND_AGE($a1)
    lw      $t0,CRS_LINE($a1)
    addiu   $t1,$t0,-2
    sync

    /* RHT1's adjacent-line observation, with all traffic after the
       first opening confined to the programmed issue slots. */
    lui     $t2,0xa440
    li      $t8,RHT_WAIT_LIMIT
    mfc0    $t7,$9
1:  rht_beam_read
    andi    $t6,$t4,0x3fe
    beq     $t6,$t1,2f
     subu   $t9,$t5,$t7
    sltu    $t9,$t9,$t8
    bnez    $t9,1b
     nop
    b       .Lcrs_fail
     nop
2:  move    $s5,$t3
    move    $s7,$t4
    rht_beam_read
    andi    $t6,$t4,0x3fe
    bne     $t6,$t1,3f
     subu   $t9,$t5,$t7
    sltu    $t9,$t9,$t8
    bnez    $t9,2b
     nop
    b       .Lcrs_fail
     nop
3:  bne     $t6,$t0,.Lcrs_fail
     move   $s6,$t5
    sw      $t4,CRS_BEAM+4($a1)
    lw      $v0,CRS_FIRST_AGE($a1)
    li      $t8,0xa0000000 | (CRS_GAP & 0x1fffffff)
    li      $t2,CRS_GAP_SHAM
    addu    $v0,$s6,$v0
    addu    $s4,$s6,$s4
    crs_wait $v0
    b       .Lcrs_first
     nop

    .org crs_image+CRS_FIRST_PC-8
.Lcrs_first:
    mfc0    $s0,$9
    nop
    lw      $t0,0($a0)
    nop
    mfc0    $s1,$9

    crs_wait $s4
    b       .Lcrs_second
     nop
    .org crs_image+CRS_SECOND_PC-8
.Lcrs_second:
    mfc0    $s2,$9
    nop
    lw      $t1,0($a2)
    nop
    mfc0    $s3,$9

    addiu   $v0,$s6,CRS_GAP_GATE
    crs_wait $v0
    b       .Lcrs_gap
     nop
    .org crs_image+CRS_GAP_PC-8
.Lcrs_gap:
    mfc0    $fp,$9
    nop
    nop                         /* optional independent uncached LW */
    nop
    mfc0    $at,$9

    addiu   $v0,$s6,CRS_FINAL_GATE
    crs_wait $v0
    li      $t9,LRS_CODE+CRS_OPEN-8
    accu_count_phase_jump

    .org crs_image+CRS_OPEN-28
    .rept 5
    nop
    .endr
    b       .Lcrs_open
     nop

    .org crs_image+CRS_OPEN
.Lcrs_open:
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

    .org crs_image+CRS_FINAL_PC
    lw      $v0,0($v1)
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t9,$9

    sw      $s5,CRS_EDGE($a1)
    sw      $s6,CRS_EDGE+4($a1)
    sw      $s7,CRS_BEAM($a1)
    sw      $s0,CRS_PREFIX($a1)
    sw      $s1,CRS_PREFIX+4($a1)
    sw      $s2,CRS_PREFIX+8($a1)
    sw      $s3,CRS_PREFIX+12($a1)
    sw      $fp,CRS_GAP_STAMPS($a1)
    sw      $at,CRS_GAP_STAMPS+4($a1)
    sw      $t3,CRS_STAMPS($a1)
    sw      $t4,CRS_STAMPS+4($a1)
    sw      $t5,CRS_STAMPS+8($a1)
    sw      $t6,CRS_STAMPS+12($a1)
    sw      $t7,CRS_STAMPS+16($a1)
    sw      $t9,CRS_STAMPS+20($a1)
    sw      $t0,CRS_VALUES($a1)
    sw      $t1,CRS_VALUES+4($a1)
    sw      $t2,CRS_VALUES+8($a1)
    sw      $v0,CRS_VALUES+12($a1)
    lui     $t3,0xa440
    lw      $t4,16($t3)
    sw      $t4,CRS_BEAM+8($a1)
    crs_dtags CRS_DPOST
    crs_itags CRS_IPOST
    b       .Lcrs_restore
     ori    $v0,$zero,1
.Lcrs_fail:
    sw      $t4,CRS_BEAM+8($a1)
    sw      $t5,CRS_EDGE+4($a1)
    move    $v0,$zero
.Lcrs_restore:
    lw      $t6,CRS_SAVE_TAG($a1)
    lw      $t7,CRS_SAVE_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    .irp reg,0,1,2,3,4,5,6,7
    ld      $s\reg,CRS_SAVE_REGS+8*\reg($a1)
    .endr
    ld      $fp,CRS_SAVE_REGS+64($a1)
    jr      $ra
     nop
    .org crs_image+CRS_CODE_BYTES
crs_end:
crs_gap_load:
    lw      $t2,0($t8)
    .set pop

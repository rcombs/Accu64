#include "sysad_width_read_layout.h"
#include "cpu/count_phase_gate.inc"

    .set noreorder
    .set noat
    .section .rodata,"a",@progbits
    .balign 32
    .globl accu_swr_image, accu_swr_end, accu_swr_store, accu_swr_slots, accu_swr_ops
    .globl accu_srt_image, accu_srt_end, accu_srt_store, accu_srt_slots
    .globl accu_srt_prime, accu_srt_dirty
    .globl accu_swp_image, accu_swp_end, accu_swp_store, accu_swp_slots, accu_swp_second
    .globl accu_swc_image, accu_swc_end, accu_swc_slots, accu_swc_close, accu_swc_later
    .globl accu_srd_width_image, accu_srd_width_end, accu_srd_width_store, accu_srd_width_slots, accu_srd_width_ops
    .globl accu_swe_image, accu_swe_end, accu_swe_store, accu_swe_close, accu_swe_ops

    .macro swr_stamp first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro swr_image image,end,store,slots,count,tags,age,row_turn=0,paired=0,capacity=0,successor_width=0,endpoint=0
\image:
    lw      $a3,SWR_PHASE($a0)
    lw      $a1,SWR_SINK($a0)
    lw      $a2,SWR_READ($a0)
    .if \endpoint
    lw      $v1,SWE_DATA($a0)
    lw      $v0,SWE_NEXT_DATA($a0)
    .else
    li      $v1,SWR_HIGH
    dsll32  $v1,$v1,0
    li      $t0,SWR_LOW
    or      $v1,$v1,$t0
    .endif
    .if \paired
    /* The cached live line supplying the second address is warmed before BANK. */
    lw      $zero,SWR_PAIR_SINK($a0)
    .endif
    .if \capacity
    lw      $zero,SWR_CAP_HIT($a0)
    move    $v0,$zero
    .endif
    li      $t0,SWR_CODE
    addiu   $t1,$t0,\end-\image
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop

    /* Resample a rising RI BANK before opening either RDRAM row.
       All live arguments used after the poll occupy two known lines. */
    lui     $t1,0xa470
    lui     $t2,0x0001
    move    $t5,$t2             /* Require a sampled low before the first rise. */
    mfc0    $t8,$9
    addiu   $t8,$t8,24000
    addiu   $t8,$t8,SWR_BANK_WAIT-24000
    mfc0    $t6,$9
2:  mfc0    $t0,$9
    lw      $t7,16($t1)
    mfc0    $t3,$9
    xor     $t4,$t5,$t7
    bne     $t4,$t2,3f
     and    $t4,$t7,$t2
    bnez    $t4,4f
     nop
3:  subu    $t4,$t3,$t8
    move    $t5,$t7
    bgez    $t4,7f
     move   $t6,$t0
    .rept 32
    nop
    .endr
    b       2b
     nop
7:
    jr      $ra
     nop
4:  sw      $t6,SWR_BANK($a0)
    sw      $t3,SWR_BANK+4($a0)
    sw      $t7,SWR_BANK+8($a0)
    addiu   $t3,$t3,\age
5:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,5b
     nop

    lw      $t0,SWR_PRIME($a0)
    lw      $t1,SWR_PRIME+4($a0)
    lw      $t2,SWR_ORIGIN($a0)
    .if \paired
    lw      $t8,SWR_PAIR_SINK($a0)
    dsrl32  $v0,$v1,0
    .elseif \endpoint
    lw      $t8,SWE_NEXT_ADDR($a0)
    .endif
    .if \row_turn
    li      $t6,SRT_DIRTY
    .endif
    lw      $t5,0($t0)
    or      $t5,$t5,$zero
    .if \row_turn
accu_srt_prime:
    .endif
    lw      $t6,0($t1)
    or      $t6,$t6,$zero
    sw      $t5,SWR_SEEDS($a0)
    sw      $t6,SWR_SEEDS+4($a0)

    .if \capacity || \successor_width
    li      $t8,0xa4300004        /* Fixed later MI_VERSION address. */
    .endif
    li      $t9,SWR_CODE
    addiu   $t9,$t9,.Lphase\@-\image+20
    accu_count_phase_jump $t2
.Lphase\@:
    .space 20,0
    nop                         /* Place the first Count half tap at the gate. */
    nop
    b       .Lopening\@
     nop

    .org \image+SWR_OPEN_OFF
.Lopening\@:
    swr_stamp $t1,$t2,$t3

    /* VR4300 UM §§12.6.2–4 and 12.7.2. These slots contain no
       other bus transaction, timer read or fence. The load has
       an independent address and an immediate result dependency. */
\store:
    .if !\capacity && !\endpoint
    nop
    .if \paired
    /* Independent SW slots precede the same successor schedule. */
    nop
    .endif
    .endif
\slots:
    .rept \count
    addiu   $t0,$t0,1
    .endr
    .if \capacity
accu_swc_close:
    .elseif \endpoint
accu_swe_close:
    .endif
    swr_stamp $t4,$t5,$t6
    lui     $t7,0xa470
    lw      $t0,16($t7)
    sw      $t0,SWR_BANK+12($a0)
    sw      $t1,SWR_STAMP($a0)
    sw      $t2,SWR_STAMP+4($a0)
    sw      $t3,SWR_STAMP+8($a0)
    sw      $t4,SWR_STAMP+12($a0)
    sw      $t5,SWR_STAMP+16($a0)
    sw      $t6,SWR_STAMP+20($a0)
    sw      $v0,SWR_VALUE($a0)
    .if \endpoint
    sw      $t9,SWE_DEPENDENT($a0)
    .endif
    .if \capacity
    sw      $t9,SWR_CAP_LATE($a0)
    .endif
    .if \successor_width
    sd      $v0,SRD_DATA($a0)
    sw      $t9,SRD_LATER($a0)
    .endif

    /* The cached window spans contiguous I lines. Warming and
       this audit are outside the opening-to-close interval. */
    mfc0    $t6,$28
    mfc0    $t7,$29
    li      $t0,SWR_CODE+SWR_OPEN_OFF
    addiu   $t1,$a0,SWR_TAGS
    addiu   $t2,$t0,32*\tags
6:  cache   0x04,0($t0)
    addiu   $t0,$t0,32
    nop
    nop
    mfc0    $t3,$28
    addiu   $t1,$t1,4
    bne     $t0,$t2,6b
     sw     $t3,-4($t1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    jr      $ra
     nop

    .balign 32,0
\end:
    .endm

    swr_image accu_swr_image,accu_swr_end,accu_swr_store,accu_swr_slots,SWR_SLOTS,SWR_TAG_LINES,SWR_AGE
    swr_image accu_srt_image,accu_srt_end,accu_srt_store,accu_srt_slots,SRT_SLOTS,SRT_TAG_LINES,SRT_AGE,1

accu_swr_ops:
    nop
    sw      $v1,0($a1)
    sd      $v1,0($a1)
    or      $v0,$zero,$zero
    lw      $v0,0($a2)
    or      $v0,$v0,$zero
accu_srt_dirty:
    sw      $t6,0($t1)

    .balign 32,0
    swr_image accu_swp_image,accu_swp_end,accu_swp_store,accu_swp_slots,SWR_PAIR_SLOTS,SWR_PAIR_TAGS,SWR_AGE,0,1
accu_swp_second:
    sw      $v0,0($t8)

    .balign 32,0
    swr_image accu_swc_image,accu_swc_end,.Lcapacity_store,accu_swc_slots,SWR_CAP_PRE+SWR_CAP_TAIL,SWR_CAP_TAGS,SWR_AGE,0,0,1
accu_swc_later:
    lw      $t9,0($t8)
    or      $t9,$t9,$zero

    .balign 32,0
    swr_image accu_srd_width_image,accu_srd_width_end,accu_srd_width_store,accu_srd_width_slots,SRD_SLOTS,SRD_TAG_LINES,SWR_AGE,0,0,0,1
accu_srd_width_ops:
    or      $v0,$zero,$zero
    lb      $v0,0($a2)
    lhu     $v0,0($a2)
    lw      $v0,0($a2)
    lwu     $v0,0($a2)
    ld      $v0,0($a2)
    or      $t9,$zero,$zero
    lw      $t9,0($t8)
    or      $t9,$t9,$zero

    .balign 32,0
    swr_image accu_swe_image,accu_swe_end,accu_swe_store,.Lendpoint_slots,SWE_SLOTS,SWE_TAGS,SWR_AGE,0,0,0,0,1
accu_swe_ops:
    sw      $v0,0($t8)
    xor     $t9,$v0,$v1
    mfc0    $t0,$9

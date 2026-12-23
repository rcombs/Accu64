#include "mmio_pif_sp_layout.h"
#include "cpu/count_phase_gate.inc"

    .section .rodata.mmio_pif_sp_image,"a",@progbits
    .balign 32
    .macro psp_cpu image,end,access,psr=0,psc=0,psv=0,phase=
    .globl \image,\end,\access
\image:
    addiu   $sp,$sp,-64+16*(1-\psr)
    .if \psr
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    .endif
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    addiu   $t0,$a1,\end-\image
1:  cache   0x14,0($a1)
    addiu   $a1,$a1,32
    bne     $a1,$t0,1b
     nop
    lw      $a2,PSP_TARGET($a0)
    lw      $a3,PSP_PHASE($a0)
    lw      $v0,PSP_SI_TARGET($a0)
    .if \psr
    lw      $a1,PSR_SOURCE($a0)
    lw      $t5,PSR_CPU_GATE($a0)
    .endif
    lui     $t7,0xa470
    li      $t6,PSP_EDGE_LIMIT
    mfc0    $t9,$9
    sync

    /* Require an observed low sample followed by a high sample.
       Keep both sample words and the transition bracket in registers. */
2:  mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,8f
     sll    $t4,$t2,15
    bltz    $t4,2b
     nop
3:  move    $s0,$t0
    move    $s2,$t2
    mfc0    $t0,$9
    lw      $t2,16($t7)
    mfc0    $t1,$9
    subu    $t4,$t1,$t9
    sltu    $t4,$t4,$t6
    beqz    $t4,8f
     sll    $t4,$t2,15
    bgez    $t4,3b
     nop
    move    $s1,$t1
    move    $s3,$t2
    .if \psv
    b       .Lpsv_anchor\@
     nop
.Lpsv_prime\@:
    .else
    addu    $t3,$t1,$a3
    .if \psr
    mfc0    $s6,$9
    .endif
    .endif
    .if \psr
    lw      $a3,0($a1)
    xor     $a3,$a3,$zero
    mfc0    $s7,$9
    .endif
    lui     $t7,0xa404
    ori     $t1,$zero,1
4:  mfc0    $s4,$9
    subu    $t4,$s4,$t3
    bltz    $t4,4b
     nop
    .if \psc
    /* Enter the clear-HALT store at a fixed CPU half-phase. The edge
       and prime brackets remain intact, and there are no RDRAM reads
       between the prime and the timed sampler. */
    move    $t2,$ra
    move    $v1,$a3
    bal     .Lpsc_phase\@
    .globl \phase
\phase:
     move   $a3,$zero
.Lpsc_phase\@:
    addiu   $t9,$ra,.Lpsc_release\@-.Lpsc_phase\@
    accu_count_phase_jump
    .rept 5
    nop
    .endr
.Lpsc_release\@:
    move    $ra,$t2
    move    $a3,$v1
    lui     $t7,0xa404
    mfc0    $s4,$9
    nop
    nop
    nop
    .endif
    sw      $t1,16($t7)
    sync
    mfc0    $s5,$9

    .if \psr
    addu    $t3,$s4,$t5
    .else
    li      $t2,0x1fc007c0
    mfc0    $a3,$9
    bnezl   $v0,.Lpsp_si_offered\@
     sw     $t2,0($v0)
.Lpsp_si_offered\@:
    sync
    mfc0    $v0,$9
    addiu   $t3,$s4,PSP_CPU_AGE
    .endif
5:  mfc0    $t0,$9
    subu    $t4,$t0,$t3
    bltz    $t4,5b
     nop
    .if \psr
    jr      $v0
     nop
    .if \psc
    /* The shorter runway buys the phase gate without moving the LW
       or either Count triplet at the shared scratch destination. */
    .if (accu_psr_pad_end-accu_psr_image)-(. - \image) < 4*PSC_CPU_PAD
    .error "PSC phase gate does not fit before the fixed sampler"
    .endif
    .org \image+(accu_psr_pad_end-accu_psr_image)
    .if !\psv
    .globl accu_psc_pad_end
accu_psc_pad_end:
    .endif
    .else
    .globl accu_psr_pad_end
    .rept PSR_RUNWAY
    nop
    .endr
accu_psr_pad_end:
    .endif
    .endif
    move    $v1,$zero
    mfc0    $a1,$9
    mfc0    $t5,$13
    .if \psr
    nop
    .endif
    mfc0    $t6,$9
    bnezl   $a2,6f
\access:
     lw     $v1,0($a2)
6:  xor     $v1,$v1,$zero
    mfc0    $t7,$9
    mfc0    $t8,$13
    .if \psr
    nop
    .endif

    /* The CPU only observes Cause after the load. No SP/RI/MMIO
       reads or logging can compete with the worker inside the window. */
    mfc0    $t1,$9
    move    $t9,$t1
    move    $a2,$zero
    andi    $t4,$t5,0x400
    beqz    $t4,.Lpsp_before_low\@
     move   $t0,$a1
    move    $t0,$s4
    b       9f
     move   $t1,$t6
.Lpsp_before_low\@:
    andi    $t4,$t8,0x400
    bnez    $t4,9f
     nop
    move    $t0,$t7
7:  mfc0    $t2,$9
    mfc0    $t4,$13
    mfc0    $t1,$9
    andi    $t4,$t4,0x400
    bnez    $t4,9f
     nop
    subu    $t4,$t1,$s4
    sltiu   $t4,$t4,PSP_DONE_AGE
    bnez    $t4,7b
     move   $t0,$t2
    b       9f
     ori    $a2,$zero,2
8:  b       10f
     ori    $v0,$zero,1
9:
    .if \psr
12: mfc0    $t4,$9
    subu    $t4,$t4,$s4
    sltiu   $t4,$t4,PSR_SETTLE
    bnez    $t4,12b
     nop
    sw      $s6,PSR_PRIME_LO($a0)
    sw      $s7,PSR_PRIME_HI($a0)
    sw      $a3,PSR_PRIME_WORD($a0)
    .endif
    sw      $s0,PSP_EDGE_LO($a0)
    sw      $s1,PSP_EDGE_HI($a0)
    sw      $s2,PSP_RI_LO($a0)
    sw      $s3,PSP_RI_HI($a0)
    sw      $s4,PSP_RELEASE_LO($a0)
    sw      $s5,PSP_RELEASE_HI($a0)
    sw      $t6,PSP_OPEN($a0)
    sw      $t7,PSP_CLOSE($a0)
    sw      $v1,PSP_VALUE($a0)
    sw      $t5,PSP_CAUSE_BEFORE($a0)
    sw      $t8,PSP_CAUSE_AFTER($a0)
    sw      $t0,PSP_IRQ_LO($a0)
    sw      $t1,PSP_IRQ_HI($a0)
    sw      $a1,PSP_CAUSE_OPEN($a0)
    sw      $t9,PSP_CAUSE_CLOSE($a0)
    .if !\psr
    sw      $a3,PSP_SI_LO($a0)
    sw      $v0,PSP_SI_HI($a0)
    .endif
    move    $v0,$a2
10: ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    .if \psr
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    .endif
    jr      $ra
     addiu  $sp,$sp,64-16*(1-\psr)
    .if \psv
.Lpsv_anchor\@:
    /* The RSP is still halted. Bracket one ordinary VI line edge,
       then prime and start the original PSC sampler late in that line.
       Record the realized previous edge before the measured window. */
    lui     $t7,0xa440
    mfc0    $t0,$9
    lw      $t2,16($t7)
    li      $t6,200000
    addu    $t6,$t6,$t0
11: mfc0    $t1,$9
    lw      $t4,16($t7)
    xor     $t9,$t4,$t2
    mfc0    $s6,$9
    beqz    $t9,13f
     sltiu  $t9,$t4,32
    bnez    $t9,13f
     sltiu  $t9,$t4,488
    bnez    $t9,14f
     nop
13: move    $t2,$t4
    subu    $t9,$s6,$t6
    bltz    $t9,11b
     move   $t0,$t1
    b       8b
     nop
14: sw      $t0,PSP_SI_LO($a0)
    sw      $s6,PSP_SI_HI($a0)
    sw      $t4,PSV_REF_LINE($a0)
    addu    $t3,$s6,$a3
    b       .Lpsv_prime\@
     mfc0   $s6,$9
    .endif
    .balign 32
\end:
    .endm

    psp_cpu accu_psp_image,accu_psp_image_end,accu_psp_access
    psp_cpu accu_psr_image,accu_psr_image_end,accu_psr_access,1
    psp_cpu accu_psc_image,accu_psc_image_end,accu_psc_access,1,1,0,accu_psc_release_phase
    psp_cpu accu_psv_image,accu_psv_image_end,accu_psv_access,1,1,1,accu_psv_release_phase

    .section .rodata.mmio_pif_sp_worker,"a",@progbits
    .balign 8
    .globl accu_psp_worker,accu_psp_worker_delay,accu_psp_worker_end
accu_psp_worker:
    .irp r,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    sw      $\r,PSP_REG_SAVE+4*(\r-8)($zero)
    .endr
accu_psp_worker_delay:
    ori     $8,$zero,0
    ori     $9,$zero,PSP_DMA_BYTES-1
11: addiu   $8,$8,-1
    bnez    $8,11b
     nop
    mtc0    $9,$2               /* SP_RD_LEN. */
    .macro psp_tap head,tail,busy
    lw      $\head,PSP_LOCAL($zero)
    lw      $\tail,PSP_LOCAL+PSP_DMA_BYTES-4($zero)
    mfc0    $\busy,$6           /* SP_DMA_BUSY. */
    .endm
    psp_tap 10,11,12             /* Slots 1, 2, 3 after the offer. */
    .rept 4
    nop
    .endr
    psp_tap 13,14,15             /* Slots 8, 9, 10. */
    .rept 7
    nop
    .endr
    psp_tap 16,17,18             /* Slots 18, 19, 20. */
    .rept 13
    nop
    .endr
    psp_tap 19,20,21             /* Slots 34, 35, 36. */
    .rept 21
    nop
    .endr
    psp_tap 22,23,24             /* Slots 58, 59, 60. */
    .irp r,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    sw      $\r,PSP_RESULT+4*(\r-10)($zero)
    .endr
    .irp r,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    lw      $\r,PSP_REG_SAVE+4*(\r-8)($zero)
    .endr
    break   0
     nop
accu_psp_worker_end:


    .section .rodata.mmio_sp_return_worker,"a",@progbits
    .balign 8
    .globl accu_psr_worker,accu_psr_descriptor,accu_psr_offer,accu_psr_worker_end,accu_psr_preload
accu_psr_worker:
    .irp r,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    sw      $\r,PSP_REG_SAVE+4*(\r-8)($zero)
    .endr
accu_psr_preload:
    .rept PSR_RSP_RUNWAY
    nop
    .endr
accu_psr_descriptor:
    ori     $8,$zero,0
    ori     $9,$zero,0x10       /* SET_INTR for the marked word visit only. */
accu_psr_offer:
    nop                         /* RD_LEN or parked control. */
    .rept 110
    nop                         /* Fixed observation slots patched during setup. */
    .endr
    .irp r,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    sw      $\r,PSP_RESULT+4*(\r-10)($zero)
    .endr
    .irp r,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24
    lw      $\r,PSP_REG_SAVE+4*(\r-8)($zero)
    .endr
    break   0
     nop
accu_psr_worker_end:

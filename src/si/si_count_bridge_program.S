#include "si_count_bridge_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.si_count_bridge,"a",@progbits
    .balign 32
    .globl scb_runner, scb_load, scb_dmem_runner, scb_dmem_load

    .macro scb_taps first,middle,last
    mfc0   \first,$9
    nop
    nop
    mfc0   \middle,$9
    nop
    nop
    mfc0   \last,$9
    .endm

    .macro scb_record first,middle,last,slot
    sw     \first,\slot($s0)
    sw     \middle,\slot+4($s0)
    sw     \last,\slot+8($s0)
    .endm

    .macro scb_guard index,bail
    lw     $t0,24($s4)
    lw     $t1,8($s5)
    andi   $t2,$t0,SCB_SI_ACTIVE
    andi   $t3,$t1,SCB_MI_SI
    sw     $t0,SCB_SI+4*\index($s0)
    or     $t2,$t2,$t3
    bnez   $t2,\bail
     sw    $t1,SCB_MI+4*\index($s0)
    .endm

    /* A fixed loop spans all recovered offers without new bus traffic. */
    .macro scb_wait from,counts,bail
    addiu  $t1,\from,\counts
    ori    $t7,$zero,0x2000
9:  mfc0   $t0,$9
    subu   $t0,$t0,$t1
    bgez   $t0,8f
     addiu $t7,$t7,-1
    bnez   $t7,9b
     nop
    b      \bail
     nop
8:
    .endm

    /* The DPC sample lands inside these Count triplets. Both MMIO
       observations run outside the DMEM launch and return. */
    .macro scb_dpc slot
    scb_taps $t0,$t1,$t2
    lw     $t6,16($a2)
    or     $t6,$t6,$zero
    scb_taps $t3,$t4,$t5
    scb_record $t0,$t1,$t2,\slot
    scb_record $t3,$t4,$t5,\slot+12
    sw     $t6,\slot+24($s0)
    .endm

    .macro scb_make_runner runner,load,dmem
\runner:
    sd     $ra,SCB_SAVED($a0)
    sd     $s0,SCB_SAVED+8($a0)
    sd     $s1,SCB_SAVED+16($a0)
    sd     $s2,SCB_SAVED+24($a0)
    sd     $s3,SCB_SAVED+32($a0)
    sd     $s4,SCB_SAVED+40($a0)
    sd     $s5,SCB_SAVED+48($a0)
    sd     $s6,SCB_SAVED+56($a0)
    move   $s0,$a0
    li     $s1,SCB_RUNNER
    addiu  $t0,$s1,.Lafter_gap\@-\runner
    sll    $t1,$a1,2
    subu   $s2,$t0,$t1
    lw     $s3,SCB_SEED($s0)
    lui    $s4,0xa480
    lui    $s5,0xa430
    .if \dmem
    li     $s6,SCB_DMEM
    .else
    li     $s6,SCB_SP
    .endif

    addiu  $t1,$s1,SCB_CODE_BYTES
    move   $t0,$s1
1:  cache  0x14,0($t0)
    addiu  $t0,$t0,32
    bne    $t0,$t1,1b
     nop
    addiu  $s1,$s1,.Lread\@-\runner
    /* The C caller initialized the aligned live area. Touch each
       data line again before the guard. No stack is live below. */
    move   $t0,$s0
    .if \dmem
    addiu  $t1,$s0,(SCB_DMEM_LIVE_BYTES+15)&~15
    .else
    addiu  $t1,$s0,SCB_SAVED+8
    .endif
2:  lw     $t2,0($t0)
    addiu  $t0,$t0,16
    bne    $t0,$t1,2b
     nop
    sync

    scb_guard 0,.Lreturn\@
    mfc0   $t8,$9
    sw     $t8,SCB_WAIT($s0)
    scb_wait $t8,SIR_QUIET_COUNT,.Lreturn\@
    /* Bound the old-epoch reference and SP worker to the settled
       part of a rising BANK interval. Stop polling before either
       dependent read or the timed SP path. */
    sru_refresh_poll
    beqz   $v1,.Lreturn\@
     move  $t8,$t7
    sw     $v0,SCB_BANK_EDGE($s0)
    sw     $t8,SCB_BANK_EDGE+4($s0)
    lw     $t6,16($t9)
    sw     $t6,SCB_BANK_WORD($s0)
    scb_wait $t8,SCB_BANK_SETTLE,.Lreturn\@
    jalr   $s1
     nop

    /* The first reply supplies the serial reference. The optional
       DPC observation finishes before the pre-call triplet. From
       there through the SP return, the caller uses its warmed image
       and fixed live D-cache lines. The gap moves the opening phase
       without moving the SP entry, write slot or return. */
    scb_record $t0,$t1,$t2,SCB_FIRST_OPEN
    scb_record $t3,$t4,$t5,SCB_FIRST_CLOSE
    sw     $t6,SCB_WORD($s0)
    .if \dmem
    lui    $a2,0xa410
    scb_dpc SCB_DPC_PRE
    .endif
    scb_taps $t0,$t1,$t2
    jr     $s2
     nop
    .rept SCB_GAPS-1
    nop
    .endr
.Lafter_gap\@:
    jalr   $s6
     nop
    scb_taps $t3,$t4,$t5
    scb_record $t0,$t1,$t2,SCB_PRE
    scb_record $t3,$t4,$t5,SCB_POST
    .if \dmem
    move   $t8,$t3
    sw     $v0,SCB_DMEM_OLD($s0)
    sw     $v1,SCB_DMEM_NEW($s0)
    scb_dpc SCB_DPC_POST
    ori    $v0,$zero,SCB_MARK
    sw     $v0,SCB_MARKER($s0)
    .else
    sw     $v0,SCB_MARKER($s0)
    move   $t8,$t3
    .endif

    scb_guard 1,.Lreturn\@
    scb_wait $t8,SIR_QUIET_COUNT,.Lreturn\@
    jalr   $s1
     nop
    scb_record $t0,$t1,$t2,SCB_SECOND_OPEN
    scb_record $t3,$t4,$t5,SCB_SECOND_CLOSE
    sw     $t6,SCB_WORD+4($s0)
    scb_guard 2,.Lreturn\@
    ori    $t0,$zero,1
    sw     $t0,SCB_DONE($s0)
.Lreturn\@:
    move   $t0,$s0
    ld     $ra,SCB_SAVED($t0)
    ld     $s0,SCB_SAVED+8($t0)
    ld     $s1,SCB_SAVED+16($t0)
    ld     $s2,SCB_SAVED+24($t0)
    ld     $s3,SCB_SAVED+32($t0)
    ld     $s4,SCB_SAVED+40($t0)
    ld     $s5,SCB_SAVED+48($t0)
    ld     $s6,SCB_SAVED+56($t0)
    jr     $ra
     nop

    .balign 32
.Lread\@:
    /* VR4300 UM §§4.3 and 6.3.3. Both reads use this exact LW
       and dependent use, between matched half-rate Count triplets. */
    lui    $t6,0xbfc0
    scb_taps $t0,$t1,$t2
\load:
    lw     $t6,0x7fc($t6)
    or     $t6,$t6,$zero
    scb_taps $t3,$t4,$t5
    jr     $ra
     nop
    .org \runner+SCB_CODE_BYTES

    .endm

    scb_make_runner scb_runner,scb_load,0
    .balign 32
    .globl scb_sp_image, scb_write
scb_sp_image:
    nop                        /* Patched to MTC0 in the write arms. */
    .rept 4
    nop
    .endr
    ori    $v0,$zero,SCB_MARK
    jr     $ra
     nop
    .org scb_sp_image+SCB_SP_BYTES
scb_write:
    mtc0   $s3,$9
    .balign 32
    scb_make_runner scb_dmem_runner,scb_dmem_load,1

    .balign 32
    .globl scb_dmem_image, scb_dmem_store_old, scb_dmem_reset, scb_dmem_store_new
scb_dmem_image:
    /* Consecutive words from the stock Stage 1 reset path.
       Both Count results survive until return to cached code. */
    mfc0   $v0,$9
    or     $v0,$v0,$zero
    nop
    mfc0   $v1,$9
    or     $v1,$v1,$zero
    nop
    jr     $ra
     nop
    .org scb_dmem_image+SCB_SP_BYTES
scb_dmem_store_old:
    sw     $v0,SCB_DMEM_DATA($s6)
scb_dmem_reset:
    mtc0   $zero,$9
scb_dmem_store_new:
    sw     $v1,SCB_DMEM_DATA+4($s6)
    .set pop

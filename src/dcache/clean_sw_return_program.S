#include "clean_sw_return_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.clean_sw_return_image,"a",@progbits
    .balign 32
    .globl csw_image, csw_close, csw_end

    .macro data_tags output,seed=0
    move    $t3,$a0
    addiu   $t4,$a0,CSW_LINES*CSW_LINE_BYTES
    addiu   $t5,$a1,\output
    .if \seed
    lw      $t7,CSW_COLD($a1)
    sll     $t7,$t7,13
    addu    $t7,$a0,$t7
    .endif
1:
    .if \seed
    lw      $t8,0($t7)
    addiu   $t7,$t7,CSW_LINE_BYTES
    .endif
    cache   0x05,0($t3)
    addiu   $t3,$t3,CSW_LINE_BYTES
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    nop
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    .endm

    .macro code_tags output
    li      $t3,CSW_CODE+(CSW_OPEN & -32)
    addiu   $t4,$t3,32*CSW_I_LINES
    addiu   $t5,$a1,\output
1:  cache   0x04,0($t3)
    addiu   $t3,$t3,32
    addiu   $t5,$t5,4
    mfc0    $t6,$28
    nop
    bne     $t3,$t4,1b
     sw     $t6,-4($t5)
    .endm

    .macro csw_opening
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
    .endm

csw_image:
    sd      $s0,CSW_SAVED_REGS($a1)
    sd      $s1,CSW_SAVED_REGS+8($a1)
    sd      $s2,CSW_SAVED_REGS+16($a1)
    sd      $s3,CSW_SAVED_REGS+24($a1)
    sd      $s4,CSW_SAVED_REGS+32($a1)
    sd      $s5,CSW_SAVED_REGS+40($a1)
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,CSW_SAVED_TAG($a1)
    sw      $t7,CSW_SAVED_TAG+4($a1)

    li      $t3,CSW_CODE
    addiu   $t4,$t3,CSW_CODE_BYTES
1:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,1b
     nop
    data_tags CSW_PRE,1
    code_tags CSW_IPRE
    sync

    /* Observers before the gate. On the timeout path the beam check
       will reject the visit even if the register never advances. */
    lui     $s0,0xa440
    lui     $s1,0xa470
    lw      $s3,16($s1)
    /* The field was settled with both fetch windows empty. Enable
       the counter for alignment and stop VI before the warm gate. */
    ori     $t1,$zero,2
    sw      $t1,0($s0)
    sync
    mfc0    $s2,$9
    lw      $t2,16($s0)
    ori     $t1,$zero,2048
2:  mfc0    $t6,$9
    lw      $s4,16($s0)
    mfc0    $s5,$9
    bne     $s4,$t2,4f
     addiu  $t1,$t1,-1
    bnez    $t1,2b
     move   $s2,$t6
    b       4f
     li     $s4,-1
4:  sw      $zero,0($s0)
    sync
    lui     $t3,0x2000
    or      $t3,$a0,$t3
    lw      $v1,CSW_PRIME($t3)
    move    $t8,$a2
    lui     $a2,CSW_CODE>>16
    ori     $a2,$a2,(CSW_CODE & 0xffff)+(.Lreport-csw_image)
    li      $t9,CSW_CODE+CSW_PAD+20
    mfc0    $t6,$9
5:  subu    $t6,$t6,$s5
    sltiu   $t6,$t6,CSW_AGE
    bnez    $t6,5b
     mfc0   $t6,$9
    accu_count_phase_jump $t8

.Lreport:
    sw      $t3,CSW_STAMP($a1)
    sw      $t4,CSW_STAMP+4($a1)
    sw      $t5,CSW_STAMP+8($a1)
    sw      $t6,CSW_STAMP+12($a1)
    sw      $t7,CSW_STAMP+16($a1)
    sw      $t8,CSW_STAMP+20($a1)
    sw      $v0,CSW_ORDERED($a1)
    sw      $v1,CSW_PRIME_SEEN($a1)
    lw      $t3,16($s0)
    lw      $t4,16($s1)
    sw      $s2,CSW_EDGE($a1)
    sw      $s5,CSW_EDGE+4($a1)
    sw      $s4,CSW_BEAM($a1)
    sw      $t3,CSW_BEAM+4($a1)
    sw      $s3,CSW_RI($a1)
    sw      $t4,CSW_RI+4($a1)
    lw      $t3,0($s0)
    sw      $t3,CSW_VI_CONTROL($a1)
    data_tags CSW_POST
    code_tags CSW_IPOST

    lw      $t6,CSW_SAVED_TAG($a1)
    lw      $t7,CSW_SAVED_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,CSW_SAVED_REGS($a1)
    ld      $s1,CSW_SAVED_REGS+8($a1)
    ld      $s2,CSW_SAVED_REGS+16($a1)
    ld      $s3,CSW_SAVED_REGS+24($a1)
    ld      $s4,CSW_SAVED_REGS+32($a1)
    ld      $s5,CSW_SAVED_REGS+40($a1)
    jr      $ra
     nop

    .org csw_image+CSW_PAD
    .rept 5
    nop
    .endr
    b       .Lopen
     nop

    .org csw_image+CSW_OPEN
.Lopen:
    csw_opening
    /* The installer writes consecutive SW and NOP slots, then copies
       csw_close directly after the last slot. No branch is timed. */
    .org csw_image+CSW_CODE_BYTES
csw_close:
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    nop
    nop
    mfc0    $t8,$9
    sync
    mfc0    $v0,$9
    jr      $a2
     nop
csw_end:
    .if (CSW_BODY + CSW_LINES*7*4 + (csw_end-csw_close)) > CSW_CODE_BYTES
    .error "Clean allocating store train exceeds the warmed image"
    .endif

    .balign 32
    .globl csp_image
csp_image:
    sd      $s0,CSW_SAVED_REGS($a1)
    sd      $s1,CSW_SAVED_REGS+8($a1)
    sd      $s2,CSW_SAVED_REGS+16($a1)
    sd      $s3,CSW_SAVED_REGS+24($a1)
    sd      $s4,CSW_SAVED_REGS+32($a1)
    sd      $s5,CSW_SAVED_REGS+40($a1)
    mfc0    $t6,$28
    mfc0    $t7,$29
    sw      $t6,CSW_SAVED_TAG($a1)
    sw      $t7,CSW_SAVED_TAG+4($a1)

    lw      $t3,CSP_RESIDENT($a1)
    lw      $t4,CSP_DIRTY($a1)
    lw      $s1,CSP_INCOMING($a1)
    lw      $s2,CSP_WRITE($a1)
    lw      $t5,0($t3)
    li      $t6,CSP_DIRTY_WORD
    beqz    $t4,1f
     nop
    sw      $t6,0($t3)
1:  cache   0x05,0($a0)
    nop
    mfc0    $t6,$28
    sw      $t6,CSW_PRE($a1)

    li      $t3,CSW_CODE
    addiu   $t4,$t3,CSW_CODE_BYTES
2:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,2b
     nop
    code_tags CSW_IPRE
    sync

    /* Anchor before the final primes. After them the path to SW and
       its closing triplet touches registers and warm I-cache only. */
    sru_refresh_poll
    move    $s4,$v0
    move    $s5,$t7
    beqz    $v1,.Lcsp_restore
     lw     $s3,16($t9)
    li      $s0,CSP_DONOR_PRIME | 0x20000000
    lw      $s0,0($s0)
    beqz    $s2,.Lcsp_read
     nop
    li      $v1,CSP_WRITE_WORD
    b       .Lcsp_drain
     sw     $v1,0($s1)
.Lcsp_read:
    lw      $v1,0($s1)
    or      $v1,$v1,$zero
.Lcsp_drain:
    sync
    mfc0    $s2,$9
    move    $t8,$a2
    lui     $a2,CSW_CODE>>16
    ori     $a2,$a2,(CSW_CODE & 0xffff)+(.Lcsp_report-csp_image)
    li      $t9,CSW_CODE+CSW_PAD+20
    addiu   $t2,$s5,CSP_AGE
3:  mfc0    $t6,$9
    subu    $t6,$t6,$t2
    bltz    $t6,3b
     nop
    accu_count_phase_jump $t8

.Lcsp_report:
    sw      $t3,CSW_STAMP($a1)
    sw      $t4,CSW_STAMP+4($a1)
    sw      $t5,CSW_STAMP+8($a1)
    sw      $t6,CSW_STAMP+12($a1)
    sw      $t7,CSW_STAMP+16($a1)
    sw      $t8,CSW_STAMP+20($a1)
    sw      $v0,CSW_ORDERED($a1)
    sw      $v1,CSW_PRIME_SEEN($a1)
    sw      $s0,CSP_REMOTE_SEEN($a1)
    sw      $s2,CSP_DRAIN($a1)
    sw      $s4,CSW_EDGE($a1)
    sw      $s5,CSW_EDGE+4($a1)
    sw      $s3,CSW_RI($a1)
    lui     $t3,0xa470
    lw      $t4,16($t3)
    sw      $t4,CSW_RI+4($a1)
    lui     $t3,0xa440
    lw      $t4,0($t3)
    sw      $t4,CSW_VI_CONTROL($a1)
    cache   0x05,0($a0)
    nop
    mfc0    $t6,$28
    sw      $t6,CSW_POST($a1)
    code_tags CSW_IPOST
    ori     $t6,$zero,1
    sw      $t6,CSP_COMPLETE($a1)

.Lcsp_restore:
    lw      $t6,CSW_SAVED_TAG($a1)
    lw      $t7,CSW_SAVED_TAG+4($a1)
    mtc0    $t6,$28
    mtc0    $t7,$29
    ld      $s0,CSW_SAVED_REGS($a1)
    ld      $s1,CSW_SAVED_REGS+8($a1)
    ld      $s2,CSW_SAVED_REGS+16($a1)
    ld      $s3,CSW_SAVED_REGS+24($a1)
    ld      $s4,CSW_SAVED_REGS+32($a1)
    ld      $s5,CSW_SAVED_REGS+40($a1)
    jr      $ra
     nop

    .org csp_image+CSW_PAD
    .rept 5
    nop
    .endr
    b       .Lcsp_open
     nop

    .org csp_image+CSW_OPEN
.Lcsp_open:
    csw_opening
    .org csp_image+CSW_CODE_BYTES
    .set pop

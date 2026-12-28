#include "cart_issuer_posting_layout.h"
#include "cart_fetch_turnaround_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.cart_issuer_posting,"a",@progbits
    .balign 32
    .globl cpw_runner, cpw_runner_end

    .macro cpw_caller name,end,ingress=0
\name:
    addiu   $sp,$sp,-16
    sd      $s0,0($sp)
    sd      $ra,8($sp)
    move    $s0,$a0
    .if \ingress
    move    $k1,$a1
    .endif
    lw      $a1,CPW_ENTRY($s0)
    lw      $a0,CPW_TARGET($s0)
    lw      $a3,CPW_PHASE($s0)
    li      $t0,CPW_CODE
    .if \ingress
fst_warm_limit:
    .endif
    addiu   $t1,$t0,\end-\name
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    /* KSEG0 is below KSEG1 as a 32-bit unsigned address. */
    lui     $t1,0xa000
    sltu    $t1,$a1,$t1
    beqz    $t1,2f
     nop
    cache   0x14,0($a1)
    cache   0x14,32($a1)
    cache   0x14,CPW_BODY_BYTES-4($a1)
2:  lui     $a2,0xa440
    lw      $t0,16($a2)
    sw      $t0,CPW_BEAM($s0)
    lui     $v1,0xa470
    lw      $t5,16($v1)
    mfc0    $t8,$9
    ori     $t7,$zero,VWT_WAIT
    addu    $t8,$t8,$t7
    lui     $t9,1
3:  mfc0    $t2,$9
    lw      $t6,16($v1)
    mfc0    $t3,$9
    xor     $t7,$t5,$t6
    bne     $t7,$t9,4f
     and    $t7,$t6,$t9
    bnez    $t7,5f
     nop
4:  subu    $t7,$t3,$t8
    bltz    $t7,3b
     move   $t5,$t6
    b       6f
     sw     $t6,CPW_RI+8($s0)
5:  sw      $t2,CPW_RI($s0)
    sw      $t3,CPW_RI+4($s0)
    sw      $t6,CPW_RI+8($s0)
6:  addiu   $t3,$t3,VWT_AGE
    .if \ingress
    li      $t2,FST_HIGH
    dsll32  $t2,$t2,0
    li      $t8,CPW_VALUE
    or      $t2,$t2,$t8
    .else
    li      $t2,CPW_VALUE
    .endif
7:  mfc0    $t8,$9
    subu    $t8,$t8,$t3
    bltz    $t8,7b
     nop
    .if \ingress
    /* Finish a pending Count rollover before the raw modulo-six gate. */
    mfc0    $t8,$9
    sltiu   $t8,$t8,-64
    bnez    $t8,9f
     nop
8:  mfc0    $t8,$9
    bltz    $t8,8b
     nop
9:
fst_before_phase:
    lui     $t9,CPW_CODE >> 16
    ori     $t9,$t9,CPW_CODE & 0xffff
fst_phase_resume:
    .else
    li      $t9,CPW_CODE
    .endif
    addiu   $t9,$t9,.Lcpw_phase\@-\name+20
    .if \ingress
    /* The FST caller receives its DPC reference before cache setup.
       Legacy and primer schedules supply a zero origin. */
    accu_count_phase_jump $k1
    .else
    accu_count_phase_jump
    .endif
.Lcpw_phase\@:
    .space 20,0
    b       .Lcpw_call\@
     nop
    .balign 32
.Lcpw_call\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
    mfc0    $t3,$9
    .if \ingress
    .rept 8
    nop
    .endr
fst_jump:
    .endif
    jalr    $a1
     nop
    mfc0    $t7,$9
    sw      $t0,CPW_COUNT+0($s0)
    sw      $t1,CPW_COUNT+4($s0)
    sw      $t3,CPW_COUNT+8($s0)
    sw      $t4,CPW_COUNT+12($s0)
    sw      $t5,CPW_COUNT+16($s0)
    sw      $t6,CPW_COUNT+20($s0)
    sw      $t7,CPW_COUNT+24($s0)
    sw      $t8,CPW_COUNT+28($s0)
    sw      $v0,CPW_LOADED($s0)
    sw      $t9,CPW_MARKER($s0)
    lw      $t0,16($v1)
    sw      $t0,CPW_RI+12($s0)
    lw      $t0,16($a2)
    sw      $t0,CPW_BEAM+4($s0)
    ld      $s0,0($sp)
    ld      $ra,8($sp)
    jr      $ra
     addiu  $sp,$sp,16
    .balign 32
\end:
    .endm

    cpw_caller cpw_runner,cpw_runner_end

    /* The loaded overlay maps these exact bytes back to a read-only ROM
       span. Each replica has the same low ROM address bits and uses only
       registers for state. VR4300 UM §§4.9, 6.3.3 and 12.6.3 describe the
       write buffer, half-rate Count, and uncached write requests. */
    .macro cpw_block name,words,store
    .balign CPW_ROM_STRIDE
\name:
    mfc0    $t4,$9
    .set cpw_offset, (CPW_WORDS-\words)*4
    .rept \words
    .if \store
    sw      $t2,cpw_offset($a0)
    .else
    nop
    .endif
    .set cpw_offset, cpw_offset+4
    .endr
    mfc0    $t5,$9
    lw      $v0,(CPW_WORDS-1)*4($a0)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    mfc0    $t8,$9
    jr      $ra
     ori    $t9,$zero,CPW_COOKIE+\words*2+\store
    .org \name+CPW_BODY_BYTES
    .endm

    .globl cpw_blocks, cpw_blocks_end
    .balign CPW_ROM_STRIDE
cpw_blocks:
    cpw_block .Ldry1,1,0
    cpw_block .Lsw1,1,1
    cpw_block .Ldry5,5,0
    cpw_block .Lsw5,5,1
    cpw_block .Ldry8,8,0
    cpw_block .Lsw8,8,1
    .balign CPW_ROM_STRIDE
cpw_blocks_end:

    .globl fst_runner, fst_runner_end, fst_jump, fst_ingress_sw
    .globl fst_warm_limit, fst_before_phase, fst_phase_resume
    cpw_caller fst_runner,fst_runner_end,1
fst_ingress_sw:
    sw      $t2,FST_LAST($a0)

    /* Scoped wrapper preserves prime observations across the original
       FST caller. Its stack accesses bracket the entire warmed path. */
    .globl fpr_entry, fpr_prime, fpr_load, fpr_sham, fpr_end
fpr_entry:
    addiu   $sp,$sp,-64
    sd      $ra,0($sp)
    sd      $a0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    bal     fst_runner
     nop
    mfc0    $t1,$9
    ld      $t0,8($sp)
    sw      $s1,FPR_OPEN($t0)
    sw      $s2,FPR_CLOSE($t0)
    sw      $s3,FPR_WORD($t0)
    sw      $s4,FPR_RESET($t0)
    sw      $s5,FPR_REMOTE($t0)
    sw      $t1,FPR_FINISH($t0)
    ld      $s5,48($sp)
    ld      $s4,40($sp)
    ld      $s3,32($sp)
    ld      $s2,24($sp)
    ld      $s1,16($sp)
    ld      $ra,0($sp)
    jr      $ra
     addiu  $sp,$sp,64

fpr_prime:
    lw      $s3,FPR_ADDRESS($s0)
    li      $t8,FPR_RESET_BANK
    li      $t9,FPR_RESET_ROW
    lw      $s5,0($t8)
    lw      $s4,0($t9)
    xor     $s4,$s4,$zero
    addiu   $t9,$t3,FPR_LOAD_GATE
.Lfpr_load_gate:
    mfc0    $t8,$9
    subu    $t8,$t8,$t9
    bltz    $t8,.Lfpr_load_gate
     nop
    mfc0    $s1,$9
fpr_load:
    lw      $s3,0($s3)
    xor     $s3,$s3,$zero
    mfc0    $s2,$9
    addiu   $t9,$t3,FPR_CALL_GATE
.Lfpr_call_gate:
    mfc0    $t8,$9
    subu    $t8,$t8,$t9
    bltz    $t8,.Lfpr_call_gate
     nop
    li      $t9,CPW_CODE
    b       fst_phase_resume
     nop
fpr_sham:
    or      $s3,$zero,$zero
    .balign 32
fpr_end:

    /* VR4300 UM §§12.6.3–4, 12.7.2. SW has one data cycle and
       aligned SD has two. EOK can extend the request. The issue cut
       also includes uncached opcode fetch, whose relative position
       is measured here. The ordered LW is always at the last word. */
    .macro fst_copy slots,width,id,mask,paired,late
.Lfst_block\@:
    .if \late
    nop
    .else
    mfc0    $t4,$9
    .endif
    .set fst_slot,FST_SLOTS-\slots
    .rept \slots
    .set fst_offset,fst_slot*8
    .if \paired
    /* Single stores target the ordered word. The two-store arms
       share the same two addresses and the same address order. */
    .set fst_offset,FST_LAST
    .if fst_slot != FST_SLOTS-1 && \mask != 1
    .set fst_offset,FST_LAST-8
    .endif
    .endif
    .if \late && fst_slot == 0
    mfc0    $t4,$9
    .elseif \width == 4 && ((\mask >> fst_slot) & 1)
    sw      $t2,fst_offset($a0)
    .elseif \width == 8 && ((\mask >> fst_slot) & 1)
    sd      $t2,fst_offset($a0)
    .else
    nop
    .endif
    .set fst_slot,fst_slot+1
    .endr
    mfc0    $t5,$9
    lw      $v0,FST_LAST($a0)
    or      $v0,$v0,$zero
    mfc0    $t6,$9
    mfc0    $t8,$9
    jr      $ra
     ori    $t9,$zero,FST_COOKIE+\id
    .if \slots == FST_SLOTS && . - .Lfst_block\@ != CPW_BODY_BYTES
    .error "eight-slot cartridge bodies must share the ordered load and return offsets"
    .endif
    /* The packer aligns overlays to 16 bytes. Stepping by 80 gives
       exactly one page-aligned entry for every possible pack offset. */
    .org .Lfst_block\@+FST_ROM_COPY
    .endm

    .macro fst_block slots,width,id,mask=0xff,paired=0,late=0
    .rept FST_ROM_COPIES
    fst_copy \slots,\width,\id,\mask,\paired,\late
    .endr
    .endm

    .globl fst_blocks, fst_blocks_end, fsp_blocks_end
    .balign CPW_ROM_STRIDE
fst_blocks:
    fst_block 1,0,0
    fst_block 1,4,1
    fst_block 1,8,2
    fst_block 8,0,3
    fst_block 8,4,4
    fst_block 8,8,5
    .balign CPW_ROM_STRIDE
fst_blocks_end:
    /* Partial bodies differ from FST1 NOP8 only at the selected
       stores, or by swapping the first MFC0 with its successor. */
    fst_block 8,4,3,0x01,1
    fst_block 8,4,3,0x80,1
    fst_block 8,4,3,0x81,1
    fst_block 8,4,3,0xc0,1
    fst_block 8,8,3,0x01,1
    fst_block 8,8,3,0x80,1
    fst_block 8,8,3,0x81,1
    fst_block 8,8,3,0xc0,1
    fst_block 8,0,3,0,0,1
fsp_blocks_end:
    .set pop

#include "icache_index_restart_layout.h"

    .balign 32
    .globl irp_helper, irp_cache, irp_bridge, irp_sham

    .macro irp_read_tag offset,base
    cache   0x04,\offset(\base)
    nop
    nop
    mfc0    $v0,$28
    nop
    .endm

    .macro irp_tags out
    irp_read_tag 0,$a0
    sw      $v0,\out($a2)
    irp_read_tag 32,$a0
    sw      $v0,\out+4($a2)
    irp_read_tag 64,$a0
    sw      $v0,\out+8($a2)
    .endm

    .macro irp_open_triplet first,mid,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \mid,$9
    nop
    nop
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro irp_runner image,offer,close
\image:
    /* Warm the full runner and all four observer indices before
       acquiring the RI edge. No stack, output or cached data loads
       lie between the final RDRAM prime and the return bracket. */
    sd      $s0,IRP_SAVED_REGS($a2)
    sd      $s1,IRP_SAVED_REGS+8($a2)
    sd      $s2,IRP_SAVED_REGS+16($a2)
    sd      $s3,IRP_SAVED_REGS+24($a2)
    sd      $s4,IRP_SAVED_REGS+32($a2)
    sd      $s5,IRP_SAVED_REGS+40($a2)
    sd      $s6,IRP_SAVED_REGS+48($a2)
    sd      $s7,IRP_SAVED_REGS+56($a2)
    sd      $fp,IRP_SAVED_FP($a2)
    mfc0    $t3,$28
    mfc0    $t4,$29
    sw      $t3,IRP_SAVED_TAG($a2)
    sw      $t4,IRP_SAVED_TAG+4($a2)
    dmfc0   $t3,$14
    sd      $t3,IRP_SAVED_EPC($a2)
    lw      $s0,IRP_PRIME_ADDR($a2)
    lw      $s1,IRP_BRIDGE_ADDR($a2)
    lw      $a1,IRP_ORIGIN($a2)
    lw      $v1,IRP_OPERAND($a2)
    move    $at,$a1
    move    $t8,$a3
    sw      $ra,IRP_SAVED_RETURN($a2)
    move    $fp,$zero
    move    $k1,$zero
    beqz    $s1,1f
     nop
    lui     $t3,(IRP_CODE >> 16)
    ori     $t3,$t3,%lo(IRP_CODE+(.Lirp_redirected\@-\image))
    dmtc0   $t3,$14
1:  li      $t3,IRP_CODE
    addiu   $t4,$t3,IRP_PHASE_BYTES
2:  cache   0x14,0($t3)
    addiu   $t3,$t3,32
    bne     $t3,$t4,2b
     nop
    cache   0x14,0($a0)
    cache   0x14,32($a0)
    cache   0x14,64($a0)
    li      $t3,IRP_BRIDGE_LINE
    cache   0x14,0($t3)
    sync
    irp_tags IRP_TAG_BEFORE

    /* A read-only RI bank edge avoids sampling at the transition
       itself. VI is only sampled outside the worker's timing window. */
    lui     $s2,0xa470
    lw      $t0,16($s2)
    mfc0    $t1,$9
    addiu   $t1,$t1,IRP_EDGE_LIMIT
    lui     $t2,1
3:  mfc0    $s3,$9
    lw      $s6,16($s2)
    mfc0    $s4,$9
    xor     $t3,$t0,$s6
    and     $t4,$s6,$t2
    bne     $t3,$t2,4f
     subu   $t5,$s4,$t1
    bnez    $t4,5f
     nop
4:  bltz    $t5,3b
     move   $t0,$s6
    /* A static bank bit still exports timing and tags. Equal anchor
       endpoints flag the fallback as ineligible for paired grading. */
    move    $s3,$s4
5:  lui     $t3,0xa440
    lw      $s5,16($t3)
    /* Set the open row for the primer after the last device read. The
       worker and both gates execute from warmed I-cache from here. */
    lui     $t3,%hi(IVP_PAGE_PRIME | 0x20000000)
    lw      $zero,%lo(IVP_PAGE_PRIME)($t3)
    addiu   $t3,$s4,IRP_EDGE_AGE
    lui     $t9,(IRP_CODE >> 16)
    ori     $t9,$t9,%lo(IRP_CODE+(.Lirp_pad\@-\image)+20)
6:  mfc0    $t6,$9
    subu    $t6,$t6,$t3
    bltz    $t6,6b
     nop
    accu_count_phase_jump $a1

.Lirp_pad\@:
    .rept 5
    nop
    .endr
    b       .Lirp_prime\@
     nop
.Lirp_prime\@:
    irp_open_triplet $t3,$t4,$t5
    lw      $s0,0($s0)
    or      $s0,$s0,$zero
    mfc0    $a1,$9
    mfc0    $k0,$9
    beqz    $s1,.Lirp_direct\@
     move   $s7,$zero

    /* VR4300 UM §16 ERET resumes at EPC without a delay slot.
       Both mirrors enter EXL with CPU interrupts already masked.
       ERET is the only executed instruction in the bridge line. */
    mfc0    $v0,$12
    ori     $v0,$v0,2
    mtc0    $v0,$12
    nop
    nop
    nop
    mfc0    $fp,$9
    mfc0    $s7,$9
    jr      $s1
     nop
.Lirp_redirected\@:
    mfc0    $s1,$9
    mfc0    $k1,$9
    b       .Lirp_second_gate\@
     nop
.Lirp_direct\@:
    move    $s1,$zero
.Lirp_second_gate\@:
    /* Preserve the primer observations and redirect Count endpoints
       across the gate after the last external request. */
    move    $t0,$t3
    move    $t1,$t4
    move    $a3,$t8
    lui     $t9,(IRP_CODE >> 16)
    ori     $t9,$t9,%lo(IRP_CODE+(.Lirp_second_branch\@-\image))
    accu_count_phase_jump $at
    .balign 32
    .rept 5
    nop
    .endr
.Lirp_second_branch\@:
    b       .Lirp_measure\@
     move   $a3,$s7
.Lirp_measure\@:
    mfc0    $t6,$9
    move    $t3,$t0
    move    $t4,$t1
    mfc0    $t7,$9
    nop
    nop
    nop
    nop
    mfc0    $t8,$9
    move    $t9,$s1
\offer:
    jalr    $a0
     nop
\close:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t2,$9

    sw      $v0,IRP_MARKER($a2)
    irp_tags IRP_TAG_AFTER
    sw      $s3,IRP_EDGE($a2)
    sw      $s4,IRP_EDGE+4($a2)
    sw      $s6,IRP_RI($a2)
    lw      $v0,16($s2)
    sw      $v0,IRP_RI+4($a2)
    sw      $s5,IRP_BEAM($a2)
    lui     $v0,0xa440
    lw      $v0,16($v0)
    sw      $v0,IRP_BEAM+4($a2)
    sw      $t3,IRP_PRIME_STAMP($a2)
    sw      $t4,IRP_PRIME_STAMP+4($a2)
    sw      $t5,IRP_PRIME_STAMP+8($a2)
    sw      $a1,IRP_PRIME_RETURN($a2)
    sw      $s0,IRP_PRIME_DATA($a2)
    sw      $t6,IRP_STAMP($a2)
    sw      $t7,IRP_STAMP+4($a2)
    sw      $t8,IRP_STAMP+8($a2)
    sw      $t0,IRP_STAMP+12($a2)
    sw      $t1,IRP_STAMP+16($a2)
    sw      $t2,IRP_STAMP+20($a2)
    sw      $a3,IRP_REDIRECT($a2)
    sw      $t9,IRP_REDIRECT+4($a2)
    sw      $k0,IRP_PRIME_NEXT($a2)
    sw      $fp,IRP_REDIRECT_PREV($a2)
    sw      $k1,IRP_REDIRECT_NEXT($a2)
    b       .Lirp_done\@
     move   $v0,$zero
.Lirp_done\@:
    ld      $t3,IRP_SAVED_EPC($a2)
    dmtc0   $t3,$14
    lw      $t3,IRP_SAVED_TAG($a2)
    lw      $t4,IRP_SAVED_TAG+4($a2)
    mtc0    $t3,$28
    mtc0    $t4,$29
    lw      $ra,IRP_SAVED_RETURN($a2)
    ld      $fp,IRP_SAVED_FP($a2)
    ld      $s0,IRP_SAVED_REGS($a2)
    ld      $s1,IRP_SAVED_REGS+8($a2)
    ld      $s2,IRP_SAVED_REGS+16($a2)
    ld      $s3,IRP_SAVED_REGS+24($a2)
    ld      $s4,IRP_SAVED_REGS+32($a2)
    ld      $s5,IRP_SAVED_REGS+40($a2)
    ld      $s6,IRP_SAVED_REGS+48($a2)
    ld      $s7,IRP_SAVED_REGS+56($a2)
    jr      $ra
     nop
    .org \image+IRP_PHASE_BYTES
    .endm

    .globl irp_phase_image, irp_phase_offer, irp_phase_return
    irp_runner irp_phase_image,irp_phase_offer,irp_phase_return


    /* Word 0 starts the marker. Words 1–7 contribute one each,
       except the patched CACHE or ALU sham. The dirty index cannot
       refill by executing the return: it lives in the next hot line.
       VR4300 UM §§11.3.3 and 16 CACHE. */
irp_helper:
    ori     $v0,$zero,IRP_SEED
    .rept 7
    addiu   $v0,$v0,1
    .endr
    addiu   $v0,$v0,16
    jr      $ra
     addiu  $v0,$v0,32
    .org irp_helper+96

irp_bridge:
    .space 28,0
    eret
    /* The next word is a BREAK so executing past ERET is observable. */
    break   0
    .org irp_bridge+64

irp_cache:
    cache   0x00,0($v1)
irp_sham:
    or      $v1,$v1,$zero

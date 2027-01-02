#include "sp_return_stream_cross_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .set noat
    .set noreorder
    .section .rodata.sp_return_stream_cross,"a",@progbits
    .balign 32
    .globl src_runner,src_runner_end,src_body,src_body_end
    .globl src_store_sham,src_load_sham,src_fallthrough

    .macro return_sampler name,dynamic=0,wide=0,body_bytes=SRC_BODY_BYTES
\name:
    /* a0 trace, a1 departing PC, a2 arriving PC, a3 desired phase.
       The launch lives in the header of the copied cached image. */
    daddiu  $sp,$sp,-80
    sd      $ra,0($sp)
    sd      $s0,8($sp)
    sd      $s1,16($sp)
    sd      $s2,24($sp)
    sd      $s3,32($sp)
    sd      $s4,40($sp)
    sd      $s5,48($sp)
    sd      $s6,56($sp)
    sd      $s7,64($sp)
    move    $s0,$a0
    lw      $s1,SRC_ORIGIN($s0)
    move    $s4,$a1
    move    $s7,$a2
    .if \dynamic
    /* Read data addresses from the row before any cache warming. */
    lw      $a0,SRC_DYNAMIC_SINK($s0)
    lw      $a1,SRC_DYNAMIC_SOURCE($s0)
    .endif
    .if \wide
    ld      $a2,SWT_DYNAMIC_VALUE($s0)
    .endif
    bal     1f
     nop
1:  addiu   $t0,$ra,\name-1b
    addiu   $s5,$t0,.Lclose\@-\name
    addiu   $s2,$t0,.Lrunway\@-\name+20
    addiu   $t1,$t0,SRC_RUN_BYTES+\body_bytes
2:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,2b
     nop
    sync

    /* The last uncached access before launch samples BANK. Keep the
       bracket and the open/close stamps in registers until return. */
    sru_refresh_poll
    beqz    $v1,.Lrestore\@
     move   $k0,$v0
    move    $s6,$t7
    lw      $k1,16($t9)
    addiu   $t1,$s6,SRC_LEAD
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t1
    bltz    $t0,3b
     nop
    move    $t9,$s2
    accu_count_phase_jump $s1
.Lrunway\@:
    .space 20,0
    b       .Lopen\@
     nop
.Lopen\@:
    /* Twelve fixed instructions prepare data operands without changing
       the selected phase of the final opening Count. */
    .if \dynamic
    .rept 4
    nop
    .endr
    .else
    li      $a0,SRC_SINK
    li      $a1,SRC_SOURCE
    .endif
    .if \wide
    move    $t2,$a2
    nop
    .else
    li      $t2,SRC_STORE_WORD
    .endif
    li      $t4,SRC_WORD
    li      $t5,SRC_KEY
    move    $t7,$zero
    nop
    mfc0    $s1,$9
    nop
    nop
    mfc0    $s2,$9
    nop
    nop
    nop
    nop
    mfc0    $s3,$9
    jr      $s4
     nop
.Lclose\@:
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    mfc0    $t4,$9
    lui     $t9,0xa470
    lw      $t9,16($t9)
    mfc0    $a3,$9
    sw      $s1,SRC_OPEN($s0)
    sw      $s2,SRC_OPEN+4($s0)
    sw      $s3,SRC_OPEN+8($s0)
    sw      $t0,SRC_CLOSE($s0)
    sw      $t1,SRC_CLOSE+4($s0)
    sw      $t4,SRC_CLOSE+8($s0)
    sw      $k0,SRC_EDGE($s0)
    sw      $s6,SRC_EDGE+4($s0)
    sw      $k1,SRC_RI($s0)
    sw      $t9,SRC_RI+4($s0)
    sw      $a3,SRC_RI_STAMP($s0)
    sw      $v0,SRC_LOAD($s0)
    sw      $v1,SRC_RESULT($s0)
    sw      $t6,SRC_ALU($s0)
    sw      $t7,SRC_MARKER($s0)
    ori     $t0,$zero,1
    sw      $t0,SRC_DONE($s0)
.Lrestore\@:
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    jr      $ra
     daddiu $sp,$sp,80
    .org \name + SRC_RUN_BYTES
\name\()_end:
    .endm

    return_sampler src_runner

    /* Run JR at line +0x18 and enter a nonconsecutive line at +0x00.
       See VR4300 UM §§4.2 and 4.6.5 for the delay and load-use slots. */
src_body:
    .space 24,0
    jr      $s7
     sw     $t2,0($a0)
    .org src_body + SRC_TARGET
    lw      $v0,0($a1)
    xor     $v1,$v0,$t5
    or      $t6,$t5,$zero
    jr      $s5
     ori    $t7,$zero,SRC_MARK
    .org src_body + SRC_BODY_BYTES
src_body_end:
src_store_sham:
    or      $t3,$t2,$zero
src_load_sham:
    or      $v0,$t4,$zero
src_fallthrough:
    or      $s4,$s7,$zero

    .globl src_turn_body
src_turn_body:
    /* The test enters at +0x18. For the straight control the branch is
       replaced with a register OR. LW stays at +0x1c and the successor
       starts a new line in the same row in either path. */
    .space 24,0
    jr      $s7
     lw     $v0,0($a1)
    .macro src_turn_target
    or      $t6,$t5,$zero
    xor     $v1,$v0,$t5
    jr      $s5
     ori    $t7,$zero,SRC_MARK
    .endm
    src_turn_target
    .org src_turn_body + SRC_TARGET
    src_turn_target
    .org src_turn_body + SRC_BODY_BYTES

    .globl srb_runner,srb_runner_end,src_gap_slot
src_gap_slot:
    or      $t3,$t5,$zero

    .balign 32
    return_sampler srb_runner,1

    .globl swt_runner,swt_runner_end,swt_stores
swt_stores:
    sb      $t2,0($a0)
    sh      $t2,0($a0)
    sw      $t2,0($a0)
    sd      $t2,0($a0)

    .balign 32
    return_sampler swt_runner,1,1,SWT_BODY_BYTES

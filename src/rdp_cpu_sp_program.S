#include "rdp_cpu_sp_layout.h"

    .set noreorder
    .set noat
    .set mips3
    .section .rodata.accu64.after_scopes.final.3.rdp_cpu_sp_program,"a",@progbits
    .balign 32

    .macro wait_for deadline, now, diff
1:  mfc0    \now,$9
    subu    \diff,\now,\deadline
    bltz    \diff,1b
     nop
    .endm

    /* Each live tap selects one register. The two cuts use the same
       address. A quiet visit executes equivalent register-only slots. */
    .macro tap lo, value, hi
    beqz    $s5,1f
     mfc0   \lo,$9
    lw      \value,0($s5)
    b       2f
     or     \value,\value,$zero
1:  move    \value,$zero
    nop
2:  mfc0    \hi,$9
    .endm

    .globl accu_rdp_joint, accu_rdp_joint_end, accu_rdp_joint_lw, accu_rdp_joint_rdlen
/* a0: fixed plan/sample. a1: invalidate clean lines after the common warm pass.
   a2: first expected RSP END. a3: fixed first-RSP-offer record. */
    .globl accu_rdp_joint_tap_delay, accu_rdp_joint_offer_delay
    .globl accu_rdp_joint_warm_end, accu_rdp_joint_tail, accu_rdp_joint_tail_close
    .globl accu_rdp_joint_cut, accu_rdp_joint_cut_base, accu_rdp_joint_cut_load, accu_rdp_joint_cut_end
accu_rdp_joint:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     nop
1:  /* Derive the installed address before preloading the fixed sampler. */
    addiu   $t8,$ra,accu_rdp_joint-1b
accu_rdp_joint_warm_end:
    addiu   $t9,$t8,accu_rdp_joint_end-accu_rdp_joint
2:  cache   0x14,0($t8)
    addiu   $t8,$t8,32
    bne     $t8,$t9,2b
     nop

    lw      $s0,JOINT_GATE($a0)
    lw      $s1,JOINT_DEMAND($a0)
    lw      $s2,JOINT_SP_REG($a0)
    lw      $s3,JOINT_SP_DATA($a0)
    lw      $s4,JOINT_ORDER($a0)
    lw      $s5,JOINT_TAP($a0)
    move    $t8,$s1
    addiu   $t9,$s1,JOINT_LINES*16
3:  lw      $v0,0($t8)
    addiu   $t8,$t8,16
    bne     $t8,$t9,3b
     nop
    beqz    $a1,5f
     move   $t8,$s1
4:  cache   0x11,0($t8)
    addiu   $t8,$t8,16
    bne     $t8,$t9,4b
     nop
5:  sync
    /* Finish warming before the RSP makes the large mapped offer. The
       48 refills of the common warm pass are outside the live aperture. */
    addiu   $v0,$s0,-JOINT_RELEASE_LEAD
    wait_for $v0,$t8,$t9
    lui     $t8,0xa440
    lui     $t9,0xa404
    lw      $t2,16($t8)
    ori     $v0,$zero,1
    mfc0    $t0,$9
    sw      $v0,16($t9)
    sync
    mfc0    $t1,$9
    move    $t3,$t0
    addiu   $v1,$s0,-JOINT_ANCHOR_LEAD
    lui     $t9,0xa410
.Laccept:
    mfc0    $t4,$9
    lw      $t5,4($t9)
    beq     $t5,$a2,.Laccepted
     mfc0   $t6,$9
    subu    $v0,$t6,$v1
    bltz    $v0,.Laccept
     move   $t3,$t4
    move    $t6,$zero
.Laccepted:
    lw      $t7,16($t8)
    sw      $t0,0($a3)
    sw      $t1,4($a3)
    sw      $t3,8($a3)
    sw      $t6,12($a3)
    sw      $t2,16($a3)
    sw      $t7,20($a3)
    sw      $t5,24($a3)
    .globl accu_rdp_joint_after_accept
accu_rdp_joint_after_accept:
    addiu   $v0,$s0,-JOINT_ANCHOR_LEAD
    wait_for $v0,$t8,$t9
    lui     $t8,0xa410
    lui     $t9,0xa430
    lui     $a1,0xa440
    mfc0    $t0,$9
    lw      $t1,8($t8)
    lw      $t2,4($t8)
    lw      $t3,12($t8)
    lw      $t4,8($t9)
    lw      $t5,16($a1)
    mfc0    $t6,$9
    sw      $t0,JOINT_ANCHOR+0($a0)
    sw      $t1,JOINT_ANCHOR+4($a0)
    sw      $t2,JOINT_ANCHOR+8($a0)
    sw      $t3,JOINT_ANCHOR+12($a0)
    sw      $t4,JOINT_ANCHOR+16($a0)
    sw      $t5,JOINT_ANCHOR+20($a0)
    sw      $t6,JOINT_ANCHOR+24($a0)
    wait_for $s0,$t8,$t9
    lw      $a2,16($a1)
    bnez    $s4,.Lcpu_first
     nop
    bal     .Loffer
     nop
    bal     .Lone
     nop
    b       .Lwork
     nop
.Lcpu_first:
    bal     .Lone
     nop
    bal     .Loffer
     nop
.Lwork:
accu_rdp_joint_tap_delay:
    addiu   $v0,$t1,JOINT_TAP_AGE
    wait_for $v0,$t8,$t9
    tap     $t2,$t3,$t4
accu_rdp_joint_tail:
    .set joint_offset,16
    .rept JOINT_LINES-1
    lw      $t8,joint_offset($s1)
    addu    $fp,$fp,$t8
    .set joint_offset,joint_offset+16
    .endr
accu_rdp_joint_tail_close:
    mfc0    $gp,$9
    addiu   $v0,$s0,JOINT_WINDOW
.Lwait_window:
    wait_for $v0,$t8,$t9
    tap     $t5,$t6,$t7
    lw      $a3,16($a1)
    mfc0    $v1,$9

    sw      $t0,JOINT_SP_OFFER+0($a0)
    sw      $t1,JOINT_SP_OFFER+4($a0)
    sw      $s6,JOINT_CPU_OPEN($a0)
    sw      $s7,JOINT_CPU_FIRST($a0)
    sw      $gp,JOINT_CPU_CLOSE($a0)
    sw      $fp,JOINT_CPU_SUM($a0)
    sw      $v1,JOINT_WINDOW_CLOSE($a0)
    sw      $t2,JOINT_EARLY+0($a0)
    sw      $t3,JOINT_EARLY+4($a0)
    sw      $t4,JOINT_EARLY+8($a0)
    sw      $t5,JOINT_LATE+0($a0)
    sw      $t6,JOINT_LATE+4($a0)
    sw      $t7,JOINT_LATE+8($a0)
    sw      $a2,JOINT_BEAM_START($a0)
    sw      $a3,JOINT_BEAM_END($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88

.Lone:
    bnez    $s4,1f
     addiu  $v0,$s0,24
    addiu   $v0,$s0,96
1:  wait_for $v0,$t8,$t9
    mfc0    $s6,$9
accu_rdp_joint_lw:
    lw      $t8,0($s1)
    addu    $fp,$zero,$t8
    jr      $ra
     mfc0   $s7,$9

.Loffer:
accu_rdp_joint_offer_delay:
    addiu   $v0,$s0,JOINT_SP_OFFER_AGE
    wait_for $v0,$t8,$t9
    mfc0    $t0,$9
accu_rdp_joint_rdlen:
    sw      $s3,0($s2)
    sync
    jr      $ra
     mfc0   $t1,$9
    .balign 32
accu_rdp_joint_end:

    /* The installed cut branches here after timestamping the last load.
       Only this post-measurement slot reads the selected device register. */
accu_rdp_joint_cut:
    mfc0    $s2,$9
accu_rdp_joint_cut_base:
    lui     $s3,0xa404
accu_rdp_joint_cut_load:
    lw      $s3,0($s3)
    mfc0    $s4,$9
    sw      $s2,JOINT_TAIL_READ($a0)
    sw      $s3,JOINT_TAIL_READ+4($a0)
    sw      $s4,JOINT_TAIL_READ+8($a0)
    b       .Lwait_window
     addiu  $v0,$s0,JOINT_WINDOW
    .balign 32
accu_rdp_joint_cut_end:

    .globl accu_rdp_joint_terminal, accu_rdp_joint_terminal_end
/* a0: three brackets in CURRENT, MI.DP, MI.SP order.
   a1: final RSP offer trigger, a2: expected terminal CURRENT. */
accu_rdp_joint_terminal:
    addiu   $sp,$sp,-88
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $fp,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    bal     1f
     nop
1:  addiu   $t8,$ra,accu_rdp_joint_terminal-1b
    addiu   $t9,$t8,accu_rdp_joint_terminal_end-accu_rdp_joint_terminal
2:  cache   0x14,0($t8)
    addiu   $t8,$t8,32
    bne     $t8,$t9,2b
     nop
    sync
    addiu   $s0,$a1,JOINT_TERMINAL_STEP
    li      $s1,JOINT_TERMINAL_LIMIT
    lui     $s2,0xa410
    lui     $s3,0xa430
    move    $s4,$a1
    move    $s5,$zero
    move    $s6,$a1
    move    $s7,$zero
    move    $fp,$a1
    move    $gp,$zero
.Lterminal_wait:
    wait_for $s0,$t8,$t9
    bnez    $s5,.Lterminal_mi
     nop
    mfc0    $t0,$9
    lw      $t1,8($s2)
    mfc0    $t2,$9
    beql    $t1,$a2,.Lterminal_mi
     move   $s5,$t2
    move    $s4,$t0
.Lterminal_mi:
    mfc0    $t0,$9
    lw      $t1,8($s3)
    mfc0    $t2,$9
    bnez    $s7,.Lterminal_sp
     andi   $t3,$t1,0x20
    bnezl   $t3,.Lterminal_sp
     move   $s7,$t2
    move    $s6,$t0
.Lterminal_sp:
    bnez    $gp,.Lterminal_ready
     andi   $t3,$t1,1
    bnezl   $t3,.Lterminal_ready
     move   $gp,$t2
    move    $fp,$t0
.Lterminal_ready:
    sltu    $t0,$zero,$s5
    sltu    $t1,$zero,$s7
    sltu    $t2,$zero,$gp
    and     $t0,$t0,$t1
    and     $t0,$t0,$t2
    bnez    $t0,.Lterminal_done
     addiu  $s0,$s0,JOINT_TERMINAL_STEP
    subu    $t0,$s0,$a1
    sltu    $t0,$t0,$s1
    bnez    $t0,.Lterminal_wait
     nop
.Lterminal_done:
    sw      $s4,0($a0)
    sw      $s5,4($a0)
    sw      $s6,8($a0)
    sw      $s7,12($a0)
    sw      $fp,16($a0)
    sw      $gp,20($a0)
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88
    .balign 32
accu_rdp_joint_terminal_end:

    .globl accu_rdp_joint_rsp, accu_rdp_joint_rsp_end
accu_rdp_joint_rsp:
    lw      $8,4($0)
    mtc0    $8,$9
1:  mfc0    $8,$4
    andi    $8,$8,0x400
    beqz    $8,1b
     nop
    lw      $8,8($0)
    mtc0    $8,$9
2:  mfc0    $8,$4
    andi    $8,$8,0x80
    beqz    $8,2b
     nop
    lw      $8,0($0)
    mtc0    $8,$9
    ori     $8,$zero,0x4000
    mtc0    $8,$4
    break   0
    nop
accu_rdp_joint_rsp_end:

    .balign 32
    .globl accu_rdp_joint_age, accu_rdp_joint_age_end, accu_rdp_joint_age_load, accu_rdp_joint_age_rdlen
    .globl accu_rdp_joint_age_offer_lead
/* Installed immediately after the shared first-END acceptance stores.
   t6 is the acceptance closing Count. s4 is the requested read age,
   s5 is the selected address, and s3 is zero in the parked-SP arm. */
accu_rdp_joint_age:
    beqz    $t6,.Lage_return
     addu   $s7,$t6,$s4
accu_rdp_joint_age_offer_lead:
    addiu   $v0,$s7,-JOINT_AGE_SP_LEAD
    wait_for $v0,$t8,$t9
    mfc0    $s0,$9
    beqz    $s3,.Lage_sham
     nop
accu_rdp_joint_age_rdlen:
    sw      $s3,0($s2)
    b       .Lage_offered
     sync
.Lage_sham:
    nop
    nop
    sync
.Lage_offered:
    mfc0    $s1,$9
    wait_for $s7,$t8,$t9
    mfc0    $t0,$9
accu_rdp_joint_age_load:
    lw      $t1,0($s5)
    or      $t1,$t1,$zero
    mfc0    $t2,$9
    sw      $s0,JOINT_SP_OFFER($a0)
    sw      $s1,JOINT_SP_OFFER+4($a0)
    sw      $t0,JOINT_TAIL_READ($a0)
    sw      $t1,JOINT_TAIL_READ+4($a0)
    sw      $t2,JOINT_TAIL_READ+8($a0)
.Lage_return:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $fp,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,88
accu_rdp_joint_age_end:

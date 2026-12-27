#include "rdk_sp_write_service_layout.h"
#include "cpu/count_phase_gate.inc"
#include "rdram/sru_refresh_poll.inc"

    .section .rodata.rdk_sp_write_service_image,"a",@progbits
    .set push
    .set noreorder
    .set noat
    .balign 32
    .globl rsw_image,rsw_image_end
    .globl rsw_first_local,rsw_second_local,rsw_third_local
    .globl rsw_primer_base,rsw_prepared_primer
    .globl rsw_first_local_setup,rsw_second_local_setup
    .globl rsw_first_local_offer,rsw_second_local_offer,rsw_choose_train
    .globl rsw_full_budget,rsw_full_load,rsw_full_clear_gate,rsw_save,rsw_save_done
    .globl rsw_poll_result
    .globl rsw_warm_extent,rsw_full_prepare,rsw_full_open
    .globl rsw_launch_short_end,rsw_launch_idle,rsw_launch_end

    .macro rsw_span result,lower,upper
    dsll32  \result,\lower,0
    dsll32  \upper,\upper,0
    dsrl32  \upper,\upper,0
    or      \result,\result,\upper
    .endm

    .macro rsw_wait
    beqz    $s4,.Lwait_done\@
     move   $t3,$s4
.Lwait_step\@:
    bnez    $t3,.Lwait_step\@
     addiu  $t3,$t3,-1
.Lwait_done\@:
    .endm

    .macro rsw_issue result,local_slot
\local_slot:
    addiu   $t0,$zero,0x1000
\local_slot\()_setup:
    sw      $t0,0($s7)
    sw      $s1,4($s7)
    mfc0    $t0,$9
\local_slot\()_offer:
    sw      $s2,12($s7)
    mfc0    $t1,$9
    rsw_span \result,$t0,$t1
    addu    $s1,$s1,$s3
    .endm

    /* Every taken poll path reads only SP registers. Count bounds the
       read, and the last set and first clear timestamps stay in GPRs. */
    .macro rsw_poll offset,last,clear,remaining,first=0
    .if \first
rsw_full_prepare:
    .endif
    move    \last,$zero
    .if \first
rsw_full_budget:
    .endif
    lui     \remaining,RSW_BUDGET >> 16
.Lfull_read\@:
    .if \first
rsw_full_open:
    .endif
    mfc0    $t0,$9
    .if \first
rsw_full_load:
    .endif
    lw      $v0,\offset($s7)
    mfc0    $t1,$9
    rsw_span \clear,$t0,$t1
    .if \first
    bnez    $ra,.Lfull_sampled\@
     nop
    move    $ra,\clear
.Lfull_sampled\@:
    .endif
    addiu   \remaining,\remaining,-1
    .if \first
rsw_full_clear_gate:
    .endif
    beqz    $v0,.Lfull_clear\@
     nop
    beqz    \remaining,.Lsave
     move   \last,\clear
    rsw_wait
    b       .Lfull_read\@
     nop
.Lfull_clear\@:
    .endm

rsw_image:
    addiu   $sp,$sp,-96
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    sd      $s8,64($sp)
    sd      $gp,72($sp)
    sd      $ra,80($sp)
    move    $s0,$a0
    move    $s8,$a1

    li      $t9,RSW_CODE
rsw_warm_extent:
    addiu   $t1,$t9,rsw_image_end-rsw_image
1:  cache   0x14,0($t9)
    addiu   $t9,$t9,32
    bne     $t9,$t1,1b
     nop

    lw      $s1,RSW_DEST($s0)
    lw      $s2,RSW_COMMAND($s0)
    lw      $s3,RSW_BYTES($s0)
    lw      $s4,RSW_DWELL($s0)
    lw      $s5,RSW_DELAY($s0)
    lw      $s6,RSW_DESCRIPTORS($s0)
    lw      $a3,RSW_PHASE($s0)
    lui     $s7,0xa404
    lui     $k0,0xa000
rsw_primer_base:
    or      $k0,$s1,$k0
    sru_refresh_poll 4096
    addiu   $t8,$t7,RSW_BANK_AGE
    rsw_span $gp,$v0,$t7
    beqz    $v1,.Lno_edge
     nop
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t8
    bltz    $t0,1b
     nop
    li      $t9,RSW_CODE
    addiu   $t9,$t9,.Lrunway-rsw_image+20
    accu_count_phase_jump $s8
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     nop
.Lopen:
    /* VR4300 User's Manual §6.3.3. Use the shared 3/5-clock opening
       triplet. The register-only packing fills the four middle slots. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    rsw_span $k1,$t0,$t1
    mfc0    $s8,$9
    nop
    mfc0    $t0,$9
    lw      $a0,-8($k0)
    mfc0    $t1,$9
    rsw_span $k0,$t0,$t1
    move    $v1,$zero               /* done */
    move    $ra,$zero               /* first observed poll */
    move    $a2,$zero
    move    $a3,$zero
    move    $t4,$zero
    move    $t5,$zero
    move    $t6,$zero
    move    $t8,$zero               /* BUSY clear */
    rsw_issue $a1,rsw_first_local
    addiu   $s6,$s6,-1
rsw_choose_train:
    bnez    $s6,.Ltrain
     nop

    mfc0    $t0,$9
    addu    $t2,$t0,$s5
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t2
    bltz    $t0,1b
     nop
    move    $s5,$zero
    move    $s6,$zero
    move    $s1,$zero
    b       .Lbusy
     move   $s2,$zero

.Ltrain:
    /* Fill the queue with the second offer before any active status
       read. Observe each FULL fall independently, then the final drain. */
    rsw_issue $a2,rsw_second_local
    rsw_poll 20,$s5,$s6,$t4,1
    rsw_issue $a3,rsw_third_local
    rsw_poll 20,$s1,$s2,$t5

.Lbusy:
    move    $s3,$zero
    lui     $t6,RSW_BUDGET >> 16
1:  /* This paired FULL read shares the cadence in all BUSY arms. */
    mfc0    $t0,$9
    lw      $v0,20($s7)
    mfc0    $t1,$9
    rsw_span $t2,$t0,$t1
    bnez    $ra,2f
     nop
    move    $ra,$t2
2:
    bnez    $v0,.Lsave
     nop
    mfc0    $t0,$9
    lw      $v0,24($s7)
    mfc0    $t1,$9
    rsw_span $t8,$t0,$t1
    addiu   $t6,$t6,-1
    beqz    $v0,.Lsave
     sltiu  $v1,$v0,1
    beqz    $t6,.Lsave
     move   $s3,$t8
    rsw_wait
    b       1b
     nop

.Lsave:
rsw_save:
    sw      $a0,RSW_PRIMER_WORD($s0)
    sd      $gp,RSW_BANK($s0)
    sd      $k1,RSW_OPEN($s0)
    sd      $k0,RSW_PRIMER($s0)
    sd      $a1,RSW_OFFER+0($s0)
    sd      $a2,RSW_OFFER+8($s0)
    sd      $a3,RSW_OFFER+16($s0)
    sd      $ra,RSW_FIRST_POLL($s0)
    sd      $s5,RSW_FULL_LAST+0($s0)
    sd      $s1,RSW_FULL_LAST+8($s0)
    sd      $s6,RSW_FULL_FREE+0($s0)
    sd      $s2,RSW_FULL_FREE+8($s0)
    sd      $s3,RSW_BUSY_LAST($s0)
    sd      $t8,RSW_BUSY_FREE($s0)
    sw      $t4,RSW_POLLS+0($s0)
    sw      $t5,RSW_POLLS+4($s0)
    sw      $t6,RSW_POLLS+8($s0)
rsw_save_done:
    sw      $v1,RSW_DONE($s0)
    sw      $s8,RSW_PHASE_STAMP($s0)
.Lno_edge:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    ld      $s8,64($sp)
    ld      $gp,72($sp)
    ld      $ra,80($sp)
    jr      $ra
     addiu  $sp,$sp,96
    .balign 32
rsw_image_end:
rsw_prepared_primer:
    lw      $k0,RSW_PRIMER_WORD($s0)
rsw_poll_result:
    sw      $v0,RSW_DONE($s0)

    /* Only the one-trip launch fixture includes this appendix in its
       warmed image. Its outgoing branch replaces the original last
       sample initialization and keeps the budget in the delay slot.
       Return to the same opening mfc0 for every positive gap. */
    .balign 32
    .rept RSW_LAUNCH_SHORT_CYCLES-2
    nop
    .endr
rsw_launch_short_end:
    b       rsw_full_open
     nop
rsw_launch_idle:
    ori     $s5,$zero,(RSW_LAUNCH_IDLE_CYCLES-4)/2-1
    nop
1:  bnez    $s5,1b
     addiu  $s5,$s5,-1
    b       rsw_full_open
     nop
    .balign 32
rsw_launch_end:
    .set pop

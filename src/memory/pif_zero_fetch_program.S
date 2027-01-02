#include "pif_zero_fetch_layout.h"
#include "rdram/sru_refresh_poll.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.accu64.after_scopes.final.181.pif_zero_fetch,"a",@progbits
    .balign 32
    .globl pzf_image,pzf_end,pzf_control,pzf_first_lw,pzf_second_lw,pzf_opcodes,pzf_stub

    .macro pzf_taps first,middle,last
    mfc0    \first,$9
    nop
    nop
    mfc0    \middle,$9
    nop
    nop
    mfc0    \last,$9
    .endm

    .macro pzf_save offset,first,middle,last
    sw      \first,\offset($a0)
    sw      \middle,\offset+4($a0)
    sw      \last,\offset+8($a0)
    .endm

    .macro pzf_begin bytes,restore,warm_limit=,line_start=,line_ready=,reject=0x100b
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
    sd      $fp,72($sp)
    lw      $s6,PZF_EXTRA_CLOCK($a0)
    li      $t0,PRR_CODE
    .ifnb \warm_limit
\warm_limit:
    .endif
    addiu   $t1,$t0,\bytes
.Lwarm\@:
    cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,.Lwarm\@
     nop

    /* Keep auto-refresh enabled. The BANK bracket precedes the settled
       PIF anchor and every launch. Each caller controls any late taps
       between the anchor and the measured opening. */
    sru_refresh_poll 4096
    move    $s7,$v0
    move    $fp,$t7
    lui     $s3,0xa480
    lui     $s4,0xa430
    li      $s5,PRR_PIF_RAM
    lw      $s0,24($s3)
    lw      $s1,8($s4)
    mfc0    $s2,$9
    beqz    $v1,\restore
     andi   $t0,$s0,\reject
    andi    $t1,$s1,2
    or      $t0,$t0,$t1
    bnez    $t0,\restore
     ori    $t2,$zero,PRR_QUIET
.Lsettle\@:
    mfc0    $t0,$9
    subu    $t0,$t0,$s2
    sltu    $t0,$t0,$t2
    bnez    $t0,.Lsettle\@
     nop

    /* VI remains blank with its line clock enabled. Bracket a fresh
       full-line transition away from field wrap, then use Count only
       through the anchor and measured return. */
    .ifnb \line_start
\line_start:
    .endif
    lui     $t2,0xa440
    mfc0    $t0,$9
    move    $t7,$t0
    lw      $t1,16($t2)
.Lline\@:
    mfc0    $t3,$9
    lw      $t4,16($t2)
    mfc0    $t5,$9
    addiu   $v0,$t1,2
    bne     $v0,$t4,.Lnext_line\@
     addiu  $v0,$t4,-64
    sltiu   $v0,$v0,417
    beqz    $v0,.Lnext_line\@
     subu   $v0,$t5,$t0
    sltiu   $v0,$v0,PZF_LINE_BRACKET+1
    bnez    $v0,.Lline_ready\@
     nop
.Lnext_line\@:
    move    $t0,$t3
    move    $t1,$t4
    subu    $v0,$t5,$t7
    li      $v1,PZF_LINE_SEARCH
    sltu    $v0,$v0,$v1
    bnez    $v0,.Lline\@
     nop
    b       \restore
     nop
.Lline_ready\@:
    .ifnb \line_ready
\line_ready:
    .endif
    sw      $t0,PZF_LINE($a0)
    sw      $t5,PZF_LINE+4($a0)
    lw      $t8,PZF_LINE_LEAD($a0)
.Lline_wait\@:
    mfc0    $t0,$9
    subu    $t0,$t0,$t5
    sltu    $t0,$t0,$t8
    bnez    $t0,.Lline_wait\@
     nop

    move    $v0,$zero
    move    $v1,$zero
    /* VR4300 UM §§4.6.7, 6.3.3 and 12.5.4. Count runs at half
       PClock, and the SI service origin comes from the final RAM word. */
    pzf_taps $t0,$t1,$t2
    lw      $t3,0($s5)
    or      $t3,$t3,$zero
    pzf_taps $t4,$t5,$t6
    .endm

pzf_image:
    /* a0: trace, a1: uncached suffix or cached control, a2: last ROM
       word for the LW controls, a3: two-clock delay iterations. */
    pzf_begin pzf_end-pzf_image,.Lrestore
    beqz    $s6,.Lgap
     nop
    nop
.Lgap:
    bnez    $a3,.Lgap
     addiu  $a3,$a3,-1
    nop
    pzf_taps $t7,$t8,$t9
    jalr    $a1
     nop
    pzf_taps $a1,$a2,$at

    pzf_save PZF_ANCHOR_OPEN,$t0,$t1,$t2
    pzf_save PZF_ANCHOR_CLOSE,$t4,$t5,$t6
    pzf_save PZF_OPEN,$t7,$t8,$t9
    pzf_save PZF_CLOSE,$a1,$a2,$at
    sw      $t3,PZF_ANCHOR_VALUE($a0)
    sw      $v0,PZF_WITNESS($a0)
    sw      $v1,PZF_WITNESS+4($a0)
    lw      $t0,24($s3)
    lw      $t1,8($s4)
    mfc0    $t2,$9
    sw      $t0,PZF_POST_STATUS($a0)
    sw      $t1,PZF_POST_MI($a0)
    sw      $t2,PZF_POST_COUNT($a0)
.Lrestore:
    sw      $s0,PZF_PRE_STATUS($a0)
    sw      $s1,PZF_PRE_MI($a0)
    sw      $s2,PZF_QUIET_START($a0)
    sw      $s7,PZF_BANK($a0)
    sw      $fp,PZF_BANK+4($a0)
    ld      $ra,0($sp)
    ld      $s0,8($sp)
    ld      $s1,16($sp)
    ld      $s2,24($sp)
    ld      $s3,32($sp)
    ld      $s4,40($sp)
    ld      $s5,48($sp)
    ld      $s6,56($sp)
    ld      $s7,64($sp)
    ld      $fp,72($sp)
    jr      $ra
     daddiu $sp,$sp,80

    .balign 32
pzf_control:
pzf_first_lw:
    or      $v0,$zero,$zero
    or      $v0,$v0,$zero
pzf_second_lw:
    or      $v1,$zero,$zero
    or      $v1,$v1,$v0
    jr      $ra
     ori    $v0,$v0,PZF_TAG
    .balign 32
pzf_end:
pzf_opcodes:
    lw      $v0,0($a2)
    lw      $v1,0($a2)
pzf_stub:
    jr      $ra
     ori    $v0,$zero,PZF_TAG
#include "pif_zero_timer_runner.inc"
#include "pif_return_stamp_runner.inc"
    .set pop

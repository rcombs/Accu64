#include "rdp_first_command_rewrite_layout.h"
#include "cpu/count_phase_gate.inc"

    .set push
    .set noreorder
    .set noat
    .section .rodata.rdp_first_command_rewrite,"a",@progbits
    .balign 32
    .globl rfc_cpu, rfc_long, rfc_short, rfc_start, rfc_rewrite, rfc_freeze, rfc_current
    .globl rfc_offer_start, rfc_cpu_end
    .globl rfc_end_value, rfc_bank_age, rfc_ri_first
    .globl dro_warm_limit, dro_before_settle, dro_release_worker, dro_release_store, dro_release_age
    .globl dro_after_tail, dro_cpu_end, dro_rsp_sample, dro_rsp_done
    .globl dro_tail_templates
    .globl dro_order_base, dro_order_prime, dro_order_bank_age, dro_order_cpu_end
    .globl dro_order_irq_wait

    .macro triplet first,second,third
    mfc0    \first,$9
    nop
    nop
    mfc0    \second,$9
    nop
    nop
    nop
    nop
    mfc0    \third,$9
    .endm

    .macro snapshot offset
    mfc0    $t3,$9
    lw      $t4,8($s1)
    mfc0    $t5,$9
    lw      $t6,12($s1)
    mfc0    $t7,$9
    lw      $t8,0($s6)
    mfc0    $t9,$9
    sw      $t3,\offset+0($s0)
    sw      $t4,\offset+4($s0)
    sw      $t5,\offset+8($s0)
    sw      $t6,\offset+12($s0)
    sw      $t7,\offset+16($s0)
    sw      $t8,\offset+20($s0)
    sw      $t9,\offset+24($s0)
    .endm

rfc_cpu:
    addiu   $sp,$sp,-64
    sd      $s0,0($sp)
    sd      $s1,8($sp)
    sd      $s2,16($sp)
    sd      $s3,24($sp)
    sd      $s4,32($sp)
    sd      $s5,40($sp)
    sd      $s6,48($sp)
    sd      $s7,56($sp)
    move    $s0,$a0
    move    $s5,$a2
    lui     $s1,0xa410
dro_order_base:
    lui     $s2,(RFC_WORD_BUS >> 16)
    ori     $s2,$s2,(RFC_WORD_BUS & 0xffff)
    li      $s3,RFC_WORD_PHYS
rfc_end_value:
    addiu   $s4,$s3,8
    li      $s6,0xa4300008
    li      $s7,0xa4700010

    li      $t0,RFC_CODE
    addiu   $t0,$t0,.Lhot-rfc_cpu
    li      $t1,RFC_CODE
dro_warm_limit:
    addiu   $t1,$t1,rfc_cpu_end-rfc_cpu
1:  cache   0x14,0($t0)
    addiu   $t0,$t0,32
    bne     $t0,$t1,1b
     nop
    b       .Lhot
     nop

    .balign 32
.Lhot:
    /* Catch the requested polarity by reading RI only before the offer. */
    mfc0    $a0,$9
    lw      $v0,0($s7)
    addiu   $v1,$a0,RFC_BANK_WAIT
    lui     $t2,1
.Lbank:
    mfc0    $t0,$9
    lw      $t1,0($s7)
    mfc0    $t3,$9
    xor     $t4,$t1,$v0
    and     $t4,$t4,$t2
    beqz    $t4,1f
     and    $t5,$t1,$t2
    beq     $t5,$a1,2f
     nop
1:  move    $a0,$t0
    move    $v0,$t1
    subu    $t4,$t3,$v1
    bltz    $t4,.Lbank
     nop
    b       .Lreturn
     nop
2:  sw      $a0,RFC_ANCHOR+0($s0)
    sw      $t3,RFC_ANCHOR+4($s0)
    sw      $v0,RFC_ANCHOR+8($s0)
    sw      $t1,RFC_ANCHOR+12($s0)
rfc_bank_age:
    addiu   $t3,$t3,RFC_BANK_AGE
    addiu   $a1,$zero,8         /* SGI RSP Programmer's Guide, DPC STATUS set FREEZE. */
3:  mfc0    $t0,$9
    subu    $t0,$t0,$t3
    bltz    $t0,3b
     nop
    li      $t9,RFC_CODE
    addiu   $t9,$t9,.Lrunway-rfc_cpu+20
    accu_count_phase_jump
.Lrunway:
    .space 20,0
    b       rfc_offer_start
     nop

rfc_offer_start:
    triplet $t0,$t1,$t2
rfc_long:
    .space 48*4,0
rfc_short:
    .space 15*4,0
    mfc0    $a2,$9
rfc_start:
    /* VR4300 UM §4.9. The consecutive KSEG1 stores can retire
       before their side effects. No SYNC, load or stamp splits them. */
    sw      $s3,0($s1)
    sw      $s4,4($s1)
rfc_rewrite:
    sw      $s5,0($s2)
rfc_freeze:
    sw      $a1,12($s1)
rfc_current:
    snapshot RFC_EARLY
    sw      $t0,RFC_STAMPS+0($s0)
    sw      $t1,RFC_STAMPS+4($s0)
    sw      $t2,RFC_STAMPS+8($s0)
    sw      $a2,RFC_STAMPS+12($s0)
dro_before_settle:
    addiu   $a0,$t9,RFC_SETTLE
.Lsettle_wait:
1:  mfc0    $a2,$9
    subu    $a2,$a2,$a0
    bltz    $a2,1b
     nop
    snapshot RFC_HELD

    addiu   $a1,$zero,4
    mfc0    $t0,$9
    sw      $a1,12($s1)
    mfc0    $t1,$9
dro_order_irq_wait:
    addiu   $a0,$t1,RFC_IRQ_WAIT
    move    $t2,$t0
.Lirq:
    mfc0    $t3,$9
    lw      $t4,0($s6)
    mfc0    $t5,$9
    andi    $t6,$t4,0x20
    bnez    $t6,.Lirq_done
     subu   $t6,$t5,$a0
    bltz    $t6,.Lirq
     move   $t2,$t3
.Lirq_done:
    sw      $t0,RFC_THAW+0($s0)
    sw      $t1,RFC_THAW+4($s0)
    sw      $t2,RFC_IRQ+0($s0)
    sw      $t3,RFC_IRQ+4($s0)
    sw      $t5,RFC_IRQ+8($s0)
    sw      $t4,RFC_IRQ+12($s0)
    addiu   $t0,$zero,1
    sw      $t0,RFC_DONE($s0)
.Lreturn:
    ld      $s0,0($sp)
    ld      $s1,8($sp)
    ld      $s2,16($sp)
    ld      $s3,24($sp)
    ld      $s4,32($sp)
    ld      $s5,40($sp)
    ld      $s6,48($sp)
    ld      $s7,56($sp)
    jr      $ra
     addiu  $sp,$sp,64
    .balign 32
rfc_cpu_end:
    /* The alternate installer reaches these paths through relative
       branches. The original image still ends at rfc_cpu_end. */
dro_release_worker:
    lui     $t4,0xa404
    ori     $t5,$zero,1
    mfc0    $t0,$9
dro_release_store:
    sw      $t5,16($t4)
    lw      $t1,16($t4)          /* Admission witness, before the timed offer. */
    mfc0    $t2,$9
    sw      $t0,DRO_RELEASE($s0)
    sw      $t1,DRO_RELEASE_STATUS($s0)
    sw      $t2,DRO_RELEASE_CLOSE($s0)
    lw      $t0,RFC_EARLY($s0)   /* Warm the cached snapshot lines before the gate. */
    lw      $t0,RFC_EARLY+16($s0)
    lw      $t1,RFC_STAMPS($s0)
    lw      $t2,DRO_CAUSE_VALUE($s0)
    lw      $t2,DRO_FAST_VALUE($s0)
    b       rfc_bank_age+4
dro_release_age:
     addiu  $t3,$t3,RFC_BANK_AGE
    .macro dro_cause_cut age,open,value,close
    addiu   $t6,$t7,\age
1:  mfc0    $t0,$9
    subu    $t0,$t0,$t6
    bltz    $t0,1b
     nop
    mfc0    $t0,$9
    mfc0    $t1,$13
    mfc0    $t2,$9
    sw      $t0,\open($s0)
    sw      $t1,\value($s0)
    sw      $t2,\close($s0)
    .endm
dro_after_tail:
    /* Only COP0 Count, Cause and cached work until these cuts. MI masks
       only SP, so positive IP2 proves BREAK followed the local sample. */
    lw      $t7,RFC_STAMPS+12($s0)
    dro_cause_cut DRO_FAST_AGE,DRO_FAST_OPEN,DRO_FAST_VALUE,DRO_FAST_CLOSE
    dro_cause_cut DRO_CAUSE_AGE,DRO_CAUSE_OPEN,DRO_CAUSE_VALUE,DRO_CAUSE_CLOSE
    b       .Lsettle_wait
     addiu  $a0,$t9,RFC_SETTLE
    .balign 32
dro_cpu_end:
    /* DRO4 primes the two physical pages in a fixed order before the
       BANK-relative gate, outside the timed store train. */
dro_order_prime:
    li      $t4,RFC_WORD_BUS
    mfc0    $t0,$9
    lw      $t1,0($t4)
    lw      $t2,0($s2)
    mfc0    $t5,$9
    sw      $t0,DRO_ORDER_PRIME_OPEN($s0)
    sw      $t1,DRO_ORDER_PRIME_COMMAND($s0)
    sw      $t2,DRO_ORDER_PRIME_EDIT($s0)
    sw      $t5,DRO_ORDER_PRIME_CLOSE($s0)
    b       rfc_bank_age+4
dro_order_bank_age:
     addiu  $t3,$t3,RFC_BANK_AGE
    .balign 32
dro_order_cpu_end:
rfc_ri_first:
    lw      $t4,0($s7)          /* RI_REFRESH alternate at the fixed first LW PC. */
dro_tail_templates:
    or      $t4,$zero,$zero
    or      $t6,$zero,$zero
    or      $t8,$zero,$zero

    /* Only data local to SP. The NOP runway is filled from the host. */
dro_rsp_sample:
    mfc0    $12,$10              /* SGI RSP Programmer's Guide, DPC CURRENT. */
    nop
    nop
    sw      $12,DRO_SP_RESULT($zero)
    break   0
dro_rsp_done:
    .set pop

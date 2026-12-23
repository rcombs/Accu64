#include "cp0_read_consumer_layout.h"
#include "cpu/count_phase_gate.inc"

.section .rodata.cp0_read_consumer,"a",@progbits
.balign 32
.set noreorder
.globl cru_image, cru_open, cru_producer_slots, cru_consumer, cru_close
cru_image:
    /* a0=sample, a1=DPC Count origin, a2=installed entry, a3=phase. */
    .set offset,0
    .rept CRU_CODE_BYTES / 32
    cache   0x14,offset($a2)
    .set offset,offset+32
    .endr
    sync
    ori     $v0,$zero,CRU_SENTINEL
    ori     $v1,$zero,CRU_INDEPENDENT
    addiu   $t9,$a2,.Lrunway-cru_image+20
    ori     $a2,$zero,CRU_SENTINEL
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     dsll32 $t9,$v1,0                  /* Unequal to every sign-extended MFC0. */

.Lopen:
    /* VR4300 User's Manual §6.3.3. Decode both Count halves without
       consuming a timestamp in the tested instruction window. */
    mfc0    $t0,$9
    move    $t3,$t9                    /* A stale branch operand reverses the outcome. */
    ori     $t4,$zero,CRU_OR_BITS
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
cru_open:
    mfc0    $t2,$9
    nop
cru_producer_slots:
    nop                               /* Early MFC0 or NOP. */
    nop                               /* Gap marker or adjacent MFC0. */
cru_consumer:
    nop                               /* Selected ALU instruction or branch. */
    ori     $t8,$zero,1                /* Harmless delay-slot witness. */
    ori     $t8,$zero,2                /* Skipped by the taken branch. */
    nop
cru_close:
    mfc0    $t5,$9
    nop
    nop
    mfc0    $t6,$9
    nop
    nop
    mfc0    $t7,$9
    sw      $t0,0($a0)
    sw      $t1,4($a0)
    sw      $t2,8($a0)
    sw      $t5,12($a0)
    sw      $t6,16($a0)
    sw      $t7,20($a0)
    sw      $t3,24($a0)
    sw      $v0,28($a0)
    sw      $a2,32($a0)
    jr      $ra
     sw     $t8,36($a0)
    .org cru_image + CRU_CODE_BYTES

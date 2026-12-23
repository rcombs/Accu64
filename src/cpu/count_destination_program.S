#include "count_destination_layout.h"
#include "cpu/count_phase_gate.inc"

.section .rodata.count_destination,"a",@progbits
.balign 32
.set noreorder
.globl cdi_image, cdi_open, cdi_slots, cdi_second, cdi_close
cdi_image:
    /* a0=output, a1=free-running Count origin, a2=installed entry,
       a3=phase relative to the origin. Warm only this worker. */
    .set offset,0
    .rept CDI_CODE_BYTES / 32
    cache   0x14,offset($a2)
    .set offset,offset+32
    .endr
    sync
    addiu   $t9,$a2,.Lrunway-cdi_image+20
    ori     $a2,$zero,CDI_BEFORE
    accu_count_phase_jump $a1
.Lrunway:
    .rept 5
    nop
    .endr
    b       .Lopen
     ori    $t4,$zero,CDI_OTHER

.Lopen:
    /* VR4300 User's Manual §6.3.3. Resolve both Count halves with
       triplets whose destination registers are separate from the pair. */
    mfc0    $t0,$9
    nop
    nop
    mfc0    $t1,$9
    nop
    nop
    nop
    nop
cdi_open:
    mfc0    $t2,$9
    nop
    nop
cdi_slots:
    /* Patch the branch and first MFC0 into the first two words for
       the gap arm or the second and third words for the adjacent arm. */
    nop
    nop
    nop
cdi_second:
    mfc0    $t3,$9
    nop
    nop
cdi_close:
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
    sw      $t4,28($a0)
    jr      $ra
     sw     $a2,32($a0)
    .org cdi_image + CDI_CODE_BYTES

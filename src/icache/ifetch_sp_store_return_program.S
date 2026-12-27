#include "ifetch_count_reset_layout.h"

    .set push
    .set noreorder
    .section .rodata.ifetch_sp_store_return,"a",@progbits
    .balign 32
    .globl srt_prefix,srt_body_ops,srt_jump,srt_suffix,srt_suffix_end

srt_prefix:
    lui     $t2,SCR_BODY>>16     /* The installer selects the suffix bank. */
    ori     $t2,$t2,SCR_BODY & 0xffff
    or      $t0,$s6,$zero

srt_body_ops:
    mfc0    $t0,$9
    or      $t1,$s6,$zero
    sw      $s6,0($s1)
    or      $t1,$t0,$zero
    sw      $t0,0($s1)

srt_jump:
    jr      $t2
     nop

srt_suffix:
    /* The same slots execute in cached RAM and in SP memory.
       The second Count read is three instructions after the first.
       Count advances at half PClock (VR4300 UM §6.3.3). */
    mfc0    $v1,$9
    nop
    nop
    mfc0    $v0,$9
    or      $a3,$t0,$zero
    ori     $a1,$zero,SCR_TAG
    jr      $ra
     nop
srt_suffix_end:
    .set pop

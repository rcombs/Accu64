    .set push
    .set noreorder
    .set noat
    .section .rodata.instruction_latch,"a",@progbits
    .balign 4
    .globl sil_ops
sil_ops:
    lui     $a0,0x3402          /* Upper half of ORI v0, zero, tag. */
    ori     $a0,$a0,0           /* Patched replacement immediate. */
    ori     $v0,$zero,0xdde1    /* A missing tag leaves a distinct value. */
    sw      $a0,0($a1)          /* a1 is the uncached entry address. */
    ori     $v0,$zero,0         /* Patched instruction in the stream. */

    .globl sil_follow_ops
sil_follow_ops:
    ori     $a3,$zero,0x7c8a    /* The cached caller records the path marker. */
    ori     $a3,$zero,0x280e    /* In the skipped fall-through only. */
    or      $t0,$s6,$zero       /* Control for the older disjoint SW. */
    sw      $s6,0($a1)
    mfc0    $a0,$9              /* Count after the tag, returned by the SCE1 caller. */
    .set pop

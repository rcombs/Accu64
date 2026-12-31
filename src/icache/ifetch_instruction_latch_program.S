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
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.dpc_fetch_source_literals,"a",@progbits
    .balign 4
    .globl dfs_seed_old, dfs_copy_independent, dfs_store_independent

/* Literal replacements in the private copy of the DCE1 caller/body. */
dfs_seed_old:
    ori     $t0,$zero,0x6def
dfs_copy_independent:
    or      $v0,$a2,$zero
dfs_store_independent:
    sw      $a2,0($a2)
    .set pop

    .set push
    .set noreorder
    .set noat
    .section .rodata.dpc_fetch_source_literals,"a",@progbits
    .balign 4
    .globl dfs_seed_old, dfs_copy_independent, dfs_store_independent
    .globl dfs_clear_lead, dfs_tap_count, dfs_copy_early, dfs_gap_count

/* Literal replacements in the private copy of the DCE1 caller/body. */
dfs_seed_old:
    ori     $t0,$zero,0x6def
dfs_copy_independent:
    or      $v0,$a2,$zero
dfs_store_independent:
    sw      $a2,0($a2)
dfs_clear_lead:
    or      $t0,$zero,$zero
dfs_tap_count:
    mfc0    $t2,$9
dfs_copy_early:
    or      $t4,$t2,$zero
dfs_gap_count:
    mfc0    $t6,$9              /* The cached return overwrites t6 before reading it. */
    .set pop

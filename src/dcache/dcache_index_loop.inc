/* IDs 32–35 and the short row-turn scope execute this same hot loop. */
    .macro dcache_index_loop address,count
.Lindex_loop\@:
    cache   0x01,0(\address)
    addiu   \count,\count,-1
    bnez    \count,.Lindex_loop\@
     addiu  \address,\address,16
    .endm

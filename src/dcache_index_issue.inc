    .macro index_issue_loop index, limit, begin, end
    mfc0    \begin,$9
    nop
    nop
.Lindex_issue\@: cache 0x01,0(\index)
    addiu   \index,\index,LINE_BYTES
    bne     \index,\limit,.Lindex_issue\@
     nop
    mfc0    \end,$9
    .endm

/* BVI1's four-slot cached fill body, with the store in the delay slot. */
    .macro accu_cache_fill_step stride,store,pointer,limit,test,retry
    addiu   \pointer,\pointer,\stride
    sltu    \test,\pointer,\limit
    bnez    \test,\retry
     \store $zero,-\stride(\pointer)
    .endm

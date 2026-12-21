#define ICACHE_BANK_SETTLE 128
#define ICACHE_BANK_TIMEOUT 12000
#define ICACHE_BANK_ENABLED 0x20000

#ifdef __ASSEMBLER__
    /* Both users have parked DMA and prepared the I-cache tags. Keep the
       bank witness and deadline in registers until the timed routine ends. */
    .macro icache_bank_gate lo,hi,raw,port,bank,prior,deadline,work,stamp,timeout
    lui     \port,0xa470
    mfc0    \lo,$9
    lw      \prior,16(\port)
    mfc0    \deadline,$9
    lui     \bank,1
    nop
    nop
    addiu   \deadline,\deadline,ICACHE_BANK_TIMEOUT
1:  mfc0    \stamp,$9
    lw      \raw,16(\port)
    mfc0    \hi,$9
    xor     \work,\prior,\raw
    and     \work,\work,\bank
    bnez    \work,2f
     subu   \work,\hi,\deadline
    bltz    \work,1b
     move   \lo,\stamp
    b       \timeout
     nop
2:  mfc0    \work,$9
    nop
    nop
    subu    \work,\work,\hi
    sltiu   \work,\work,ICACHE_BANK_SETTLE
    bnez    \work,2b
     nop
    .endm
#endif

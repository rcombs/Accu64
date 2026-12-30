    /* PXS1 encodes 31, 32 and 33 serial words as 0, 01 and 011.
       Leave the former Count half within the two-tick endpoint
       uncertainty used by the retained guard ring. */
    .macro si_pxs_accumulate delta,temp,mask,done,bad
    sltiu   \temp,\delta,5
    bnez    \temp,\done
     sll    \mask,\mask,1
    addiu   \delta,\delta,-48
    sltiu   \temp,\delta,5
    bnez    \temp,.Lpxs_blocked\@
     addiu  \delta,\delta,-48
    sltiu   \temp,\delta,5
    beqz    \temp,\bad
     nop
    sll     \mask,\mask,1
    ori     \mask,\mask,1
.Lpxs_blocked\@:
    sll     \mask,\mask,1
    ori     \mask,\mask,1
    .endm

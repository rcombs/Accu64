/* One 64-bit register per D-cache line, with fixed sentinel values. */
    .macro context op first=0x5200
    .set line,0
    .irp reg,v0,v1,a0,a1,a2,a3,t0,t1,t2,t3,t4,t5,t6,t7,t8,t9
    .ifc \op,seed
    ori     $\reg,$zero,\first+line
    .else
    .ifc \op,check
    xori    $k1,$\reg,\first+line
    or      $k0,$k0,$k1
    .else
    \op     $\reg,16*line($sp)
    .endif
    .endif
    .set line,line+1
    .endr
    .endm


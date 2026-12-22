    /* The caller supplies MI, the last clear Count and the last Count
       before timeout in a0, a1 and a2. Both clocks and the MI load fit
       in one line so fetching the exit cannot delay the positive cut. */
    .macro pi_raw_poll loop
\loop:
    mfc0  $t0,$9
    lw    $v0,0($a0)
    sll   $t1,$v0,27
    mfc0  $t2,$9
    subu  $t3,$a2,$t0
    or    $t1,$t1,$t3
    bgezl $t1,\loop
     move $a1,$t0
    .if . - \loop != 32
    .error "PI IRQ polling loop must occupy one 32-byte I-cache line"
    .endif
    .endm

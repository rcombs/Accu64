/* The owning scope supplies its row, list generation and surface guards. */

static void capture(struct row *r)
{
    if (!quiet() || !prime()) {
        r->flags = BAD_SETUP;
        return;
    }
    init_plane(r, COLOR);
    init_plane(r, ZBUF);
    generate(r);
    const bool irq = r->observer == IRQ;
    WORK = (struct pipe_sample){
        .start = START, .end = END, .port = irq ? (uintptr_t)mi_interrupt : (uintptr_t)&dpc[DPC_CURRENT],
        .mask = irq ? MI_DP : 0xffffff, .targets = irq ? 1 : TP_CUTS,
        .target = {irq ? MI_DP : START + 8, START + TRI_BYTES / 2, START + TRI_BYTES,
                   START + (DRAWS / 2) * TRI_BYTES, END - 8, END},
    };
    r->ri_before = *ri;
    r->sp_before = *sp_status;
    ((void (*)(struct pipe_sample *))CODE)(&WORK);
    r->sample = WORK;
    const bool drained = accu_rdp_wait_dp();
    r->start = dpc[DPC_START];
    r->end = dpc[DPC_END];
    r->current = dpc[DPC_CURRENT];
    r->status = dpc[DPC_STATUS];
    r->pending = *mi_interrupt;
    r->sp_after = *sp_status;
    if (drained && !(r->status & DPC_BUSY))
        r->ri_after = *ri;
    *mi_mode = 0x800;
    dma_barrier();
    r->ack = *mi_interrupt;
    if (!drained || r->start != START || r->end != END || r->current != END ||
            (r->status & DPC_IDLE) || !(r->pending & MI_DP) || (r->ack & MI_DP) || !quiet())
        r->flags |= BAD_DPC;
    const struct pipe_sample *const s = &r->sample;
    if ((s->previous & 0x3fe) != PRESS_BEAM - 2 || (s->beam & 0x3fe) != PRESS_BEAM ||
            s->edge_hi - s->edge_lo >= 128 || s->offer_lo - s->edge_hi < PRESS_LAUNCH ||
            s->offer_lo - s->edge_hi >= PRESS_LAUNCH + 32 || s->offer_hi - s->offer_lo >= 64 ||
            r->sp_before != r->sp_after || !(r->ri_before & r->ri_after & 0x20000))
        r->flags |= BAD_PHASE;
    if (s->seen != s->targets || !s->polls || s->endpoint_end != END)
        r->flags |= BAD_DPC;
    for (unsigned i = 0; i < s->seen; ++i) {
        const struct pipe_cut *const cut = &s->cuts[i];
        if ((cut->first.value & s->mask) < cut->target ||
                (cut->last.hi && (cut->last.value & s->mask) >= cut->target) ||
                cut->target != s->target[i] || cut->first.hi - s->offer_hi >= TP_LIMIT ||
                (!irq && (cut->first.value > END || (cut->first.value & 7))))
            r->flags |= BAD_DPC;
    }
    if (!(r->flags & BAD_DPC))
        inspect(r);
}

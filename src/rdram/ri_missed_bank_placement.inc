static struct rmb_device rmb_device_at(unsigned index)
{
    const unsigned mi = 0xa4300000u, chip = 0xa3f00000u + index * 0x800;
    const unsigned mode = refresh_read(mi);
    struct rmb_device device;
    /* RBS1 unicast reads, with the original MI mode restored before
       any report or priming access. */
    __asm__ volatile(".set push\n\t.set noreorder\n\tsw %[read],0(%[mi])\n\tsync\n\t"
                     "lw %[type],0(%[chip])\n\tlw %[id],4(%[chip])\n\t"
                     "lw %[select],32(%[chip])\n\tlw %[maker],36(%[chip])\n\t"
                     "sw %[restore],0(%[mi])\n\tsync\n\t.set pop"
                     : [type] "=&r"(device.type), [id] "=&r"(device.id),
                       [select] "=&r"(device.select), [maker] "=&r"(device.maker)
                     : [mi] "r"(mi), [chip] "r"(chip),
                       [read] "r"((mode & 0x7fu) | 0x2000u),
                       [restore] "r"((mode & 0x7fu) | (mode & 0x200u ? 0x2000u : 0x1000u))
                     : "memory");
    return device;
}

#define RMB_BANK_TAP(lo, word, hi) \
    "mfc0 %[" #lo "],$9\n\tlw %[" #word "],0(%[status])\n\tmfc0 %[" #hi "],$9\n\t"

static void rmb_probe_row(struct rmb_placement *m)
{
    /* Retain the four samples in registers so a report spill cannot
       change the open row or write state being verified. */
    __asm__ volatile(".set push\n\t.set noreorder\n\t"
                     "lw %[prime],0(%[other])\n\tsync\n\t"
                     RMB_BANK_TAP(c0, c1, c2)
                     "sw %[value],0(%[target])\n\tsync\n\t"
                     RMB_BANK_TAP(d0, d1, d2)
                     "lw %[prime],0(%[other])\n\tsync\n\t"
                     RMB_BANK_TAP(e0, e1, e2)
                     "lw %[prime],0(%[target])\n\tsync\n\t"
                     RMB_BANK_TAP(o0, o1, o2)
                     ".set pop"
                     : [c0] "=&r"(m->clean.lo), [c1] "=&r"(m->clean.value), [c2] "=&r"(m->clean.hi),
                       [d0] "=&r"(m->dirty.lo), [d1] "=&r"(m->dirty.value), [d2] "=&r"(m->dirty.hi),
                       [e0] "=&r"(m->cleared.lo), [e1] "=&r"(m->cleared.value), [e2] "=&r"(m->cleared.hi),
                       [o0] "=&r"(m->opened.lo), [o1] "=&r"(m->opened.value), [o2] "=&r"(m->opened.hi),
                       [prime] "=&r"(m->prime)
                     : [target] "r"(m->target), [other] "r"(m->other), [status] "r"(RBS_PORT),
                       [value] "r"(RCD_PRIME_WORD) : "memory");
}
#undef RMB_BANK_TAP

static bool rmb_probe_direction(struct rmb_placement *m, unsigned old)
{
    const uint32_t begin = TICKS_READ();
    uint32_t previous = refresh_read(RI_REFRESH);
    uint32_t actual, start;
    /* Prepare only after observing a transition into the requested
       old state. Then cross the next opportunity without polling RI. */
    do {
        actual = refresh_read(RI_REFRESH);
        start = TICKS_READ();
        if (((actual ^ previous) & BANK) && !!(actual & BANK) == old)
            break;
        previous = actual;
    } while (start - begin < 20000);
    if (start - begin >= 20000)
        return false;
    struct rmb_map_edge e = {.start = start, .before_ri = actual};
    const uint32_t prepare_at = start + 256, observe_at = start + RCS_PERIOD + 160;
    __asm__ volatile(".set push\n\t.set noreorder\n\t"
                     "1: mfc0 %[store],$9\n\tnop\n\tsubu %[tmp],%[store],%[prepare]\n\t"
                     "bltz %[tmp],1b\n\tnop\n\t"
                     "sw %[value],0(%[target])\n\tsync\n\tlw %[old],0(%[status])\n\t"
                     "2: mfc0 %[end],$9\n\tnop\n\tsubu %[tmp],%[end],%[observe]\n\t"
                     "bltz %[tmp],2b\n\tnop\n\t"
                     "lw %[riword],0(%[ri])\n\tlw %[new],0(%[status])\n\t.set pop"
                     : [store] "=&r"(e.store), [end] "=&r"(e.end), [old] "=&r"(e.before_status),
                       [riword] "=&r"(e.after_ri), [new] "=&r"(e.after_status), [tmp] "=&r"(actual)
                     : [target] "r"(m->target), [prepare] "r"(prepare_at), [observe] "r"(observe_at),
                       [value] "r"(RCD_PRIME_WORD), [status] "r"(RBS_PORT), [ri] "r"(RI_REFRESH) : "memory");
    m->direction[old] = e;
    return (e.before_status & m->bit) && (e.before_ri ^ e.after_ri) == BANK &&
           e.store - prepare_at <= 16 && e.end - observe_at <= 16;
}

/* Distinguish a clean open row from a dirty row without adding an RI
   access inside any timed visit. Use the same-value store and
   disjoint 2 KiB row read employed by RBS1. */
static bool rmb_prepare_placement(volatile struct rmb_packet *p, uintptr_t target)
{
    struct rmb_placement m = {
        .target = target, .other = target ^ 0x800u,
        .bit = 0x100u << ((target & 0x1fffffffu) >> 20),
        .original = rmb_device_at(0), .expansion = rmb_device_at(2),
    };
    if (m.original.select || m.expansion.select || !m.original.type ||
        !m.expansion.type || m.original.id == m.expansion.id)
        return false;
    data_cache_hit_writeback_invalidate(CachedAddr((void *)m.other), 16);
    refresh_write(target + 4, RMB_BANK_GUARD);
    const uint32_t start = TICKS_READ(), first = refresh_read(RI_REFRESH);
    do {
        m.ri[0] = refresh_read(RI_REFRESH);
        m.water[0] = TICKS_READ();
    } while (!((first ^ m.ri[0]) & BANK) && m.water[0] - start < 20000);
    if (!((first ^ m.ri[0]) & BANK))
        return false;
    while (TICKS_READ() - m.water[0] < 256) {}

    rmb_probe_row(&m);
    m.guard = refresh_read(target + 4);
    m.ri[1] = refresh_read(RI_REFRESH);
    m.water[1] = TICKS_READ();
    const bool directions = rmb_probe_direction(&m, 0) && rmb_probe_direction(&m, 1);
    refresh_read(m.other);
    refresh_read(m.target);
    p->placement = m;
    if (m.ri[0] != m.ri[1] || m.water[1] - m.water[0] >= 1024 ||
        m.prime != RCD_PRIME_WORD || m.guard != RMB_BANK_GUARD ||
        ((m.clean.value | m.cleared.value | m.opened.value) & m.bit) || !(m.dirty.value & m.bit) ||
        !directions || (!!(m.direction[0].after_status & m.bit) == !!(m.direction[1].after_status & m.bit)))
        return false;

    /* Leave the original two instruction slots, all sample PCs and the
       warm runway fixed. The placed address is shared with the prime. */
    const uint32_t address[] = {0x3c060000u | (target >> 16), 0x34c60000u | (target & 0xffffu)};
    accu_install_code((void *)(uintptr_t)(p->code + 4 * (rmb_ram_address - rmb_sampler)),
                      address, sizeof address);
    return true;
}

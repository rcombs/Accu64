/* AIP1 uses the AIE1 offer PC, exception vector, and guarded PCM buffers. */
#define AIP_CODE __attribute__((noipa, section(".text.accu64.after_scopes.final.128.ai_admission_ip2")))

enum { AIP_MAGIC = 0x41495031, AIP_MAX_GAP = 32 };
enum { AIP_CAUSE, AIP_MI, AIP_STATUS, AIP_ACK, AIP_SHAM };
enum { AIP_ENABLED, AIP_MASKED, AIP_QUEUED, AIP_PENDING };
enum { AIP_MAX_ROWS = 2 * (10 * (AIP_MAX_GAP + 1) + 19) };

struct aip_sample {
    struct aie_sample exception;
    uint32_t tap_open, tap_word;
};

struct aip_work {
    struct aip_sample sample;
    uint32_t ri[2];
};

struct aip_ack_witness {
    uint32_t offer_lo, offer_hi, first_cause, first_close, last_pending, clear, final_cause;
};

struct aip_row {
    uint32_t mode, tap, gap, delivery, flags;
    uint32_t pre_mask, pre_mi, pre_cause, pre_status, pre_len;
    struct aip_sample sample;
    uint32_t post_mi, post_cause, post_status, post_len;
    struct aip_ack_witness ack;
    uint32_t ack_mi;
    uint32_t ri[2];
};

struct aip_packet {
    uint32_t magic, version, ready, complete, flags, scope, tv, elapsed;
    uint32_t code, offer, close, ack_code, pcm, bytes, rate, bit_rate;
    uint32_t vi, saved_status, saved_mask, row_words;
    struct accu_result grade;
    struct aip_row rows[AIP_MAX_ROWS];
};

struct aip_patch {
    uint32_t mask_offer, open;
    uint32_t cause, mi, status, ack, consume, close;
    uint32_t finish[4];
};

struct aip_case { uint8_t mode, tap, gap, delivery; };
/* Retain the quiet and MI-unmask edges, the FIFO and MI controls, and
   both sides of the foreground ACK crossing in the Default suite. */
static const struct aip_case aip_compact[] = {
    {AIP_ENABLED, AIP_CAUSE, 0, false}, {AIP_ENABLED, AIP_CAUSE, 18, false},
    {AIP_ENABLED, AIP_CAUSE, 24, false}, {AIP_ENABLED, AIP_MI, 0, false},
    {AIP_ENABLED, AIP_STATUS, 0, false}, {AIP_MASKED, AIP_CAUSE, 32, false},
    {AIP_MASKED, AIP_MI, 0, false}, {AIP_QUEUED, AIP_CAUSE, 32, false},
    {AIP_QUEUED, AIP_MI, 0, false}, {AIP_QUEUED, AIP_STATUS, 0, false},
    {AIP_PENDING, AIP_CAUSE, 0, false}, {AIP_PENDING, AIP_CAUSE, 16, false},
    {AIP_ENABLED, AIP_ACK, 0, true}, {AIP_ENABLED, AIP_ACK, 24, true},
    {AIP_ENABLED, AIP_SHAM, 0, true}, {AIP_PENDING, AIP_SHAM, 0, true},
};
_Static_assert(sizeof aip_compact / sizeof *aip_compact == 16, "AIP1 default visit count");

extern const struct aip_patch accu_aip_patch;
extern const uint32_t accu_aip_ack[], accu_aip_refresh[], accu_aie_setup_patch[], accu_aie_return[];
#define aip (*(struct aip_packet *)ACCU_SCRATCH(probe_packet))
#define aip_live (*(struct aip_work *)ACCU_SCRATCH(ai_admission_live))
ACCU_SCRATCH_CHECK(ai_admission_live, sizeof aip_live, 16);
ACCU_SCRATCH_CHECK(ai_admission_ack, AIP_ACK_BYTES, 32);
ACCU_SCRATCH_BEFORE(ai_admission_context, ai_admission_ack);
ACCU_SCRATCH_BEFORE(ai_admission_ack, ai_pcm);
_Static_assert(offsetof(struct aip_sample, tap_open) == AIP_TAP_OPEN &&
               offsetof(struct aip_sample, tap_word) == AIP_TAP_WORD &&
               sizeof aip_live.sample == AIP_SAMPLE_BYTES &&
               offsetof(struct aip_work, ri[0]) == AIP_RI_OPEN &&
               offsetof(struct aip_work, ri[1]) == AIP_RI_CLOSE && sizeof aip_live == AIP_WORK_BYTES &&
               sizeof(struct aip_ack_witness) == 28 &&
               offsetof(struct aip_packet, rows) == 96 && sizeof(struct aip_row) == 160 &&
               sizeof aip <= ACCU_probe_packet_BYTES, "AI pending, ACK and wire layouts");

static AIP_CODE void aip_install_tap(unsigned tap, unsigned mode, unsigned gap)
{
    const struct aip_patch *const p = &accu_aip_patch;
    /* Every potential tap line is installed and warmed before the offer.
       The index of the tap is the first slot after the selected gap. On
       nonzero gaps the last slot holds its preceding Count stamp. */
    uint32_t issue[40] = {mode == AIP_PENDING ? p->mask_offer : accu_aie_image[AIE_OFFER_OFFSET / 4]};
    const uint32_t ops[] = {p->cause, p->mi, p->status, p->ack, 0};
    if (gap)
        issue[gap] = p->open;
    issue[gap + 1] = ops[tap];
    issue[gap + 3] = p->consume;
    issue[gap + 4] = p->close;
    accu_install_code((void *)aip.offer, issue, sizeof issue);
}

static AIP_CODE bool aip_prime(struct aip_row *r)
{
    const bool pending = r->mode == AIP_PENDING;
    const bool queued = r->mode == AIP_QUEUED;
    *mask = (pending || r->mode == AIP_MASKED) ? 0x555 : 0x565;
    ai[AI_CONTROL] = 1;
    ai[AI_STATUS] = 0;
    __asm__ volatile("sync" ::: "memory");
    if (queued || pending) {
        ai[AI_ADDRESS] = aip.pcm;
        ai[AI_LEN] = AIE_PCM_BYTES;

        const uint32_t start = TICKS_READ();
        while (!(*mi & MI_AI))
            if (TICKS_READ() - start > 4096)
                return false;
        if (queued) {
            ai[AI_STATUS] = 0;
            __asm__ volatile("sync" ::: "memory");
        }
    }

    if (!pending)
        ai[AI_ADDRESS] = aip.pcm + AIE_SECOND - AIE_FIRST;
    r->pre_mask = *mask & 0x3f;
    r->pre_mi = *mi;
    r->pre_status = ai[AI_STATUS];
    r->pre_len = ai[AI_LEN];
    __asm__ volatile("mfc0 %0,$13" : "=r"(r->pre_cause));
    return r->pre_mask == ((pending || r->mode == AIP_MASKED) ? 0 : MI_AI) &&
           !(r->pre_cause & CPU_IP2) && !!(r->pre_mi & MI_AI) == pending &&
           (r->pre_status & (AI_BUSY | AI_FULL)) == ((queued || pending) ? AI_BUSY : 0) &&
           !!r->pre_len == (queued || pending);
}

static AIP_CODE void aip_check(struct aip_row *r)
{
    const struct aie_sample *const s = &r->sample.exception;
    if ((r->post_status & (AI_BUSY | AI_FULL)) !=
        (AI_BUSY | (r->mode == AIP_QUEUED ? AI_FULL : 0)) || !r->post_len)
        r->flags |= AIE_BAD_FIFO;
    if (r->ack_mi & MI_AI || r->ack.final_cause & CPU_IP2)
        r->flags |= AIE_BAD_DRAIN;
    /* A racing foreground ACK can clear the source before the handler reads
       it. A delivered interrupt still needs the expected vector and EPC. */
    if ((s->epc && (!r->delivery || (s->cause & 0x8000007cu) ||
                   (r->tap != AIP_ACK && (!(s->cause & CPU_IP2) || !(s->mi & MI_AI))) ||
                   s->acked & MI_AI || r->post_mi & MI_AI ||
                   s->epc < aip.offer + 4 || s->epc > aip.close || s->epc & 3)) ||
        (r->mode == AIP_MASKED && (r->post_cause & CPU_IP2)) ||
        (r->mode == AIP_QUEUED && (r->post_mi & MI_AI || r->post_cause & CPU_IP2)) ||
        (!r->delivery && r->mode != AIP_QUEUED && !(r->post_mi & MI_AI)))
        r->flags |= AIE_BAD_DELIVERY;
    if (s->runway - s->pre > 2048 || s->after - s->pre > s->runway - s->pre ||
        r->sample.tap_open - s->pre > s->after - s->pre)
        r->flags |= AIE_BAD_RESUME;
}

static AIP_CODE bool aip_visit(uint32_t cpu_masked, unsigned mode, unsigned tap,
                               unsigned gap, bool delivery)
{
    struct aip_row *const r = &aip.rows[aip.complete++];
    *r = (struct aip_row){.mode = mode, .tap = tap, .gap = gap, .delivery = delivery};
    memset(&aip_live, 0, sizeof aip_live);
    aip_live.ri[0] = AIE_RI_AGE;
    aip_install_tap(tap, mode, gap);
    if (!aip_prime(r)) {
        r->flags |= AIE_BAD_SETUP;
    } else {
        void (*const run)(struct aip_sample *, uint32_t, uint32_t, uint32_t) = (void *)aip.code;
        run(&aip_live.sample, mode == AIP_PENDING ? 0x20 : AIE_PCM_BYTES, cpu_masked | delivery, cpu_masked);
        r->sample = aip_live.sample;

        memcpy(r->ri, aip_live.ri, sizeof r->ri);
        const uint32_t age = r->sample.exception.pre - r->ri[1];
        if ((!r->ri[0] && !r->ri[1]) || r->ri[1] - r->ri[0] > 128 ||
            age < AIE_RI_AGE || age > AIE_RI_AGE + 32)
            r->flags |= AIE_BAD_RI;
        if (!gap)
            r->sample.tap_open = r->sample.exception.pre;
        __asm__ volatile("mfc0 %0,$13" : "=r"(r->post_cause));
        r->post_mi = *mi;
        r->post_status = ai[AI_STATUS];
        r->post_len = ai[AI_LEN];
        ((void (*)(struct aip_ack_witness *, uintptr_t))aip.ack_code)(&r->ack, aip.ack_code);
        r->ack_mi = *mi;
        aip_check(r);
    }

    if (!accu_overlap_ai_drain())
        r->flags |= AIE_BAD_DRAIN;
    aip.flags |= r->flags;
    return !(r->flags & (AIE_BAD_SETUP | AIE_BAD_DRAIN));
}

static AIP_CODE void aip_sweep(uint32_t cpu_masked)
{
    /* Reverse gaps, modes and observer order in the second pass. */
    const unsigned gaps = AIP_MAX_GAP + 1;
    const unsigned base = 10 * gaps;
    const unsigned ack_arms = 18;
    const unsigned cases = base + ack_arms + 1;
    for (unsigned i = 0; i < 2 * cases; ++i) {
        const unsigned pass = i < cases ? i : 2 * cases - i - 1;
        if (pass < base) {
            const unsigned gap = pass / 10;
            const unsigned control = pass % 10;
            if (control == 9) {
                if (!aip_visit(cpu_masked, AIP_PENDING, AIP_CAUSE, gap, false))
                    return;
            } else if (!aip_visit(cpu_masked, control / 3, control % 3, gap, false)) {
                return;
            }
        } else if (pass < base + ack_arms) {
            const unsigned at = pass - base;
            if (!aip_visit(cpu_masked, AIP_ENABLED, at % 2 ? AIP_SHAM : AIP_ACK, at / 2 * 4, true))
                return;
        } else if (!aip_visit(cpu_masked, AIP_PENDING, AIP_SHAM, 0, true)) {
            return;
        }
    }
}

static AIP_CODE void aip_run_compact(uint32_t cpu_masked)
{
    const unsigned cases = sizeof aip_compact / sizeof *aip_compact;
    for (unsigned i = 0; i < 2 * cases; ++i) {
        const struct aip_case c = aip_compact[i < cases ? i : 2 * cases - 1 - i];
        if (!aip_visit(cpu_masked, c.mode, c.tap, c.gap, c.delivery))
            return;
    }
}

static AIP_CODE unsigned aip_observation_errors(const struct aip_row *r)
{
    const struct aie_sample *const s = &r->sample.exception;
    const bool expected_pending = r->mode == AIP_ENABLED || r->mode == AIP_PENDING;
    unsigned flags = 0;
    if (r->delivery) {
        /* On hardware even the early ACK leaves a CPU delivery. At the
           boundary the handler may see the MI latch on either side of ACK. */
        if (!s->epc || (r->tap == AIP_ACK &&
            ((r->gap <= 16 && (s->mi & MI_AI)) || (r->gap >= 24 && !(s->mi & MI_AI)))))
            flags |= AIE_BAD_DELIVERY;
    } else {
        if (!!(r->post_cause & CPU_IP2) != expected_pending ||
            (r->tap == AIP_MI && !!(r->sample.tap_word & MI_AI) != (r->mode != AIP_QUEUED)) ||
            (r->tap == AIP_CAUSE && !expected_pending && (r->sample.tap_word & CPU_IP2)))
            flags |= AIE_BAD_DELIVERY;
        if (r->tap == AIP_STATUS && (r->sample.tap_word & (AI_BUSY | AI_FULL)) !=
            (AI_BUSY | (r->mode == AIP_QUEUED ? AI_FULL : 0)))
            flags |= AIE_BAD_FIFO;
    }
    return flags;
}

/* Follow admission from AI_LEN to the CPU interrupt input and back through
 * acknowledgement. The raw MI bit identifies the source. Cause.IP2 tells us when
 * that source became visible to the CPU. */
static AIP_CODE void aip_grade_row(struct accu_result *result, const struct aip_row *r)
{
    const struct aie_sample *const s = &r->sample.exception;
    /* Two NTSC direct-SC64 boots of 1dd75bd5c6bf2d40. Retain
       uncertainty around the sampled edges, including the Count half tick
       and RCP response variation. The limits describe observed reads. */
    static const uint8_t gap_zero[][2] = {{1, 4}, {11, 14}, {15, 19}};
    static const uint8_t spaced[][2] = {{1, 3}, {6, 14}, {11, 18}};
    if (r->tap < AIP_ACK) {
        const uint8_t *const bounds = r->gap ? spaced[r->tap] : gap_zero[r->tap];
        accu_timing_check(result, s->after - r->sample.tap_open, bounds[0], bounds[1]);
        if (r->tap == AIP_CAUSE && (r->mode == AIP_ENABLED || r->mode == AIP_PENDING)) {
            const bool pending = r->mode == AIP_PENDING;
            if (r->sample.tap_word & CPU_IP2)
                accu_timing_check(result, s->after - s->pre, pending ? 5 : 9, INT32_MAX);
            else
                accu_timing_check(result, r->sample.tap_open - s->pre, 0, pending ? 9 : 13);
        }
    }

    const bool ack_pending = r->post_cause & CPU_IP2;
    const int32_t clear = r->ack.clear - r->ack.offer_lo;
    if (ack_pending && (r->ack.first_cause & CPU_IP2)) {
        /* Cause is sampled immediately before each closing Count stamp.
           Keep the existing deadline and justify it with both sides of
           the observed transition. A poll round takes four or five Count. */
        const int32_t pending = r->ack.last_pending - r->ack.offer_lo;
        accu_timing_in_range(clear - pending, 4, 5);
        accu_timing_overlaps(pending - 1, clear, 11, 14);
    } else {
        accu_timing_check(result, clear, ack_pending ? 11 : 1, ack_pending ? 14 : 3);
    }
    if (r->delivery) {
        const bool pending = r->mode == AIP_PENDING;
        accu_timing_check(result, s->entry - s->pre, pending ? 8 : 13, pending ? 11 : 16);

        accu_timing_check(result, s->resume - s->entry, 36, 39);
    }
}

static AIP_CODE void aip_grade(struct accu_result *result)
{
    const unsigned expected = aip.scope == AIP_FULL_SCOPE ?
        AIP_MAX_ROWS : 2 * (sizeof aip_compact / sizeof *aip_compact);
    if (aip.complete != expected)
        aip.flags |= AIE_BAD_SETUP;
    if (!aip.flags)
        for (unsigned i = 0; i < aip.complete; ++i) {
            struct aip_row *const r = &aip.rows[i];
            r->flags |= aip_observation_errors(r);
            aip.flags |= r->flags;
        }

    accu_exact(result, aip.flags, 0);
    if (aip.flags)
        return;
    int32_t entry[2][2] = {};
    for (unsigned i = 0; i < aip.complete; ++i) {
        const struct aip_row *const r = &aip.rows[i];
        aip_grade_row(result, r);
        if (r->tap == AIP_SHAM && !r->gap)
            entry[i >= aip.complete / 2][r->mode == AIP_PENDING] =
                r->sample.exception.entry - r->sample.exception.pre;
    }

    for (unsigned order = 0; order < 2; ++order)
        accu_timing_check(result, entry[order][0] - entry[order][1], 3, 7);
    accu_timing_finish(result);
}

AIP_CODE void accu_ai_admission_ip2(struct accu_result *result)
{
    if (get_tv_type() != TV_NTSC) {
        accu_skip(result, ACCU_SKIP_TARGETED);
        return;
    }
    const uint32_t start = TICKS_READ();
    memset(&aip, 0, offsetof(struct aip_packet, rows));
    aip.magic = AIP_MAGIC;
    aip.version = 2;
    aip.scope = accu_test_argument();
    aip.tv = get_tv_type();
    aip.code = (uintptr_t)ACCU_SCRATCH(ai_admission_code);
    aip.offer = aip.code + AIE_OFFER_OFFSET;
    aip.close = aip.code + ((uintptr_t)accu_aie_close - (uintptr_t)accu_aie_image);
    aip.ack_code = (uintptr_t)ACCU_SCRATCH(ai_admission_ack);
    aip.pcm = PhysicalAddr(ACCU_SCRATCH(ai_pcm) + AIE_FIRST);
    aip.bytes = AIE_PCM_BYTES;
    aip.rate = 1520;
    aip.bit_rate = 15;
    aip.vi = vi[0];
    aip.saved_status = C0_STATUS();
    aip.saved_mask = *mask & 0x3f;
    aip.row_words = sizeof(struct aip_row) / 4;

    const uint32_t original = 0x08000000u | (((uintptr_t)inthandler >> 2) & 0x03ffffffu);
    if ((aip.vi & 3u) || (aip.saved_status & 0x0040001eu) || vector[0] != original || vector[1]) {
        aip.flags = AIE_BAD_SETUP;
    } else if (!accu_overlap_ai_claim(result)) {
        return;
    } else {
        saved.status = aip.saved_status;
        saved.mask = aip.saved_mask;
        saved.vector[0] = vector[0];
        saved.vector[1] = vector[1];
        __asm__ volatile("mfc0 %0,$14; mfc0 %1,$28; mfc0 %2,$29"
                         : "=r"(saved.epc), "=r"(saved.taglo), "=r"(saved.taghi));
        saved.armed = true;
        accu_on_cleanup(restore);

        const uint32_t cpu_masked = (saved.status & ~0xff07u) | CPU_IP2;
        status_write(cpu_masked);
        accu_install_code((void *)aip.code, accu_aie_image, AIE_CODE_BYTES);
        const uintptr_t setup = aip.code + ((uintptr_t)accu_aie_setup_patch - (uintptr_t)accu_aie_image);
        const uint32_t branch[] = {
            0x10000000u | ((accu_aip_refresh - accu_aie_setup_patch - 1) & 0xffffu), 0,
        };
        accu_install_code((void *)setup, branch, sizeof branch);
        const uintptr_t tail = aip.code + ((uintptr_t)accu_aie_return - (uintptr_t)accu_aie_image);
        accu_install_code((void *)tail, accu_aip_patch.finish, sizeof accu_aip_patch.finish);
        accu_install_code((void *)aip.ack_code, accu_aip_ack, AIP_ACK_BYTES);
        set_vector(0x08000000u | (((aip.code + ((uintptr_t)accu_aie_handler - (uintptr_t)accu_aie_image)) >> 2) &
                                 0x03ffffffu), 0x401b4800);
        ai[AI_DACRATE] = aip.rate;
        ai[AI_BITRATE] = aip.bit_rate;

        prepare_pcm();
        if (aip.scope == AIP_FULL_SCOPE)
            aip_sweep(cpu_masked);
        else
            aip_run_compact(cpu_masked);
        aip.flags |= check_pcm();
        restore();
    }
    aip_grade(result);
    aip.grade = *result;
    aip.elapsed = TICKS_READ() - start;
    aip.ready = 1;

    accu_probe_capture(AIP_ID, &aip, offsetof(struct aip_packet, rows) + aip.complete * sizeof(struct aip_row));
}

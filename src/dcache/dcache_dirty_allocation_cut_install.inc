enum { DPB_SCOPE = 7 };
enum { DPB_BEFORE, DPB_ACCEPT, DPB_GAP, DPB_SUCCESSOR, DPB_LEGACY };
struct dpb_plan {
    uint32_t tap, endpoint, gap, clean, fresh;
};

extern const uint32_t dpx_compare_arm[], dpx_cause[], dpx_failure[], dpx_terminal[];
extern const uint32_t dpx_drain[], dpx_drain_result[];
extern const uint32_t dpx_tag_size[], dpx_tag_base[], dpx_warm_limit[], dpx_prime[], dpx_prepare[];
extern const uint32_t dpt_hold_fresh_failed[], dpt_hold_fresh_rise[];
extern const uint32_t dpb_tail[], dpb_tail_end[], dpb_gap[], dpb_gap_return[], dpb_clean[], dpb_clean_return[];
extern const uint32_t dpb_prepare[], dpb_prepare_return[];
extern const uint32_t dpb_end_only[], dpb_end_first[], dpb_end_second[], dpb_exits[], dpb_instructions[];

_Static_assert(2 * DPB_IMAGE_BYTES <= ACCU_cache_probe_arena_BYTES,
               "DPB1 stages the template separately from the installed image");

static DSV_CODE bool dpb_install(uint32_t *code, const struct dpb_plan *plan)
{
    enum { BEFORE_SECOND = 6, AFTER_SECOND = 8, NEXT_BRANCH = 12,
           BEFORE_NEXT = 14, AFTER_NEXT = 16 };
    const size_t suffix = 4 * (dpb_tail_end - dpb_tail);
    if (suffix > DPB_IMAGE_BYTES - DPR_IMAGE_BYTES)
        return false;
    uint32_t *const image = code + DPB_IMAGE_BYTES / 4;
    uint32_t *const fresh = image + DPX_IMAGE_BYTES / 4;
    uint32_t *const tail = image + DPR_IMAGE_BYTES / 4;
    memset(image, 0, DPB_IMAGE_BYTES);
    memcpy(image, dpx_image, DPX_IMAGE_BYTES);
    memcpy(tail, dpb_tail, suffix);

    if (plan->fresh) {
        /* Run DPR1's pending-high, acknowledged-low, then rising
           Cause sequence with the external branches relocated. */
        memcpy(fresh, dpt_hold_fresh_gate, DPR_IMAGE_BYTES - DPX_IMAGE_BYTES);
        uint32_t *const failure = fresh + (dpt_hold_fresh_failed - dpt_hold_fresh_gate);
        uint32_t *const rise = fresh + (dpt_hold_fresh_rise - dpt_hold_fresh_gate);
        uint32_t *const arm = image + (dpx_compare_arm - dpx_image);
        arm[1] = arm[0];
        arm[0] = dph_branch(arm, fresh);
        *failure = dph_branch(failure, image + (dpx_failure - dpx_image));
        *rise = dph_branch(rise, image + (dpx_cause - dpx_image));
    }

    image[dpx_warm_limit - dpx_image] = dpb_instructions[1];
    uint32_t *const window = image + (dpx_taps - dpx_image);
    if (plan->endpoint == DPB_LEGACY) {
        uint32_t *const aperture = window + dpx_tap_offset(plan->tap - DPX_EARLY_START);
        aperture[0] = dpx_tap_words[0];
        aperture[2] = dpx_tap_words[1];
        accu_install_code(code, image, DPB_IMAGE_BYTES);
        return true;
    }

    image[dpx_tag_size - dpx_image] = dpb_instructions[2];
    image[dpx_tag_base - dpx_image] = dpb_instructions[3];
    /* Observe CURRENT before draining the victim. The original
       readback still checks the last evicted word after the beam
       bracket, outside the terminal Count triplet. */
    image[dpx_drain - dpx_image] = dpb_instructions[4];
    image[dpx_drain_result - dpx_image] = dpb_instructions[5];
    if (plan->clean) {
        uint32_t *const prepare = image + (dpx_prepare - dpx_image);
        uint32_t *const advance = tail + (dpb_prepare_return - dpb_tail);
        prepare[0] = dph_branch(prepare, tail + (dpb_prepare - dpb_tail));
        prepare[1] = 0;
        *advance = dph_branch(advance, prepare + 2);

        uint32_t *const prime = image + (dpx_prime - dpx_image);
        uint32_t *const back = tail + (dpb_clean_return - dpb_tail);
        *prime = dph_branch(prime, tail + (dpb_clean - dpb_tail));
        prime[1] = 0;
        *back = dph_branch(back, prime + 2);
    }

    /* The first allocating SW and the successor retain the exact
       DPX1 PCs. The 24-clock arm changes only the existing backedge
       destination. Its delay slot still completes the first line. */
    uint32_t *const target = plan->gap ? tail + (dpb_gap - dpb_tail) : window + BEFORE_NEXT;
    window[NEXT_BRANCH] = dph_branch(window + NEXT_BRANCH, target);
    uint32_t *const resume = tail + (dpb_gap_return - dpb_tail);
    *resume = dph_branch(resume, window + BEFORE_NEXT);

    uint32_t *cut = window;
    const uint32_t *end = dpb_end_only;
    if (plan->endpoint == DPB_BEFORE)
        cut += BEFORE_SECOND;
    else if (plan->endpoint == DPB_ACCEPT) {
        cut += AFTER_SECOND;
        end = dpb_end_second;
    } else if (plan->endpoint == DPB_GAP)
        cut += BEFORE_NEXT;
    else {
        cut += AFTER_NEXT;
        end = dpb_end_first;
    }
    cut[0] = dpb_instructions[0];
    cut[1] = dph_branch(cut + 1, tail + (end - dpb_tail));
    cut[2] = 0;
    for (unsigned i = 0; i < 3; ++i) {
        uint32_t *const jump = tail + dpb_exits[i];
        *jump = dph_branch(jump, image + (dpx_terminal - dpx_image));
    }
    accu_install_code(code, image, DPB_IMAGE_BYTES);
    return true;
}

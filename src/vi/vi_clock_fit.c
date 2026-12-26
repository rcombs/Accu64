#include "vi_clock_recorder.h"

#include <float.h>
#include <stddef.h>

enum { FIT_BINS = 96, FIT_TIMES = 24 };
static const unsigned times[FIT_TIMES] = {
    4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192,
    256, 384, 512, 768, 1024, 1536, 2048, 3072, 4096, 6144, 8192, 12288,
};

struct fit_bin {
    unsigned count;
    double t, y, radius;
};

struct fit_basis {
    double x[FIT_BINS], mean, ss, ys;
};

struct fit_work {
    struct fit_bin bin[FIT_BINS];
    struct fit_basis basis[FIT_TIMES];
};

struct candidate {
    unsigned order, t1, t2;
    double b, a, c, loss, score;
};

/* Keep the fit in the VI overlay. Each series runs with an argument
   bounded by range reduction, outside the sampled windows. */
static double warmup_basis(double x)
{
    unsigned halves = 0;
    while (x > 0.5) {
        x *= 0.5;
        ++halves;
    }
    double term = x, y = x;
    for (unsigned k = 2; k <= 12; ++k) {
        term *= -x / k;
        y += term;
    }
    for (unsigned k = 0; k < halves; ++k)
        y *= 2 - y;
    return y;
}

static double fit_log(double x)
{
    int power = 0;
    while (x >= 2) {
        x *= 0.5;
        ++power;
    }
    while (x < 1) {
        x *= 2;
        --power;
    }
    const double z = (x - 1) / (x + 1);
    double term = z, y = z;
    for (unsigned k = 3; k <= 21; k += 2) {
        term *= z * z;
        y += term / k;
    }
    return 2 * y + power * 0.6931471805599453;
}

static double fit_sqrt(double x)
{
    if (x <= 0)
        return 0;
    double scale = 1;
    while (x >= 4) {
        x *= 0.25;
        scale *= 2;
    }
    while (x < 1) {
        x *= 4;
        scale *= 0.5;
    }
    double root = 2;
    for (unsigned i = 0; i < 6; ++i)
        root = (root + x / root) * 0.5;
    return root * scale;
}

static double bic(double loss, unsigned n, unsigned order)
{
    const double variance = loss / n;
    return n * fit_log(variance > 0.25 ? variance : 0.25) + (2 * order + 1) * fit_log(n);
}

static int32_t rounded_ppb(double value)
{
    if (value >= INT32_MAX - 0.5) return INT32_MAX;
    if (value <= INT32_MIN + 0.5) return INT32_MIN;
    return (int32_t)(value < 0 ? value - 0.5 : value + 0.5);
}

void vdr_fit_trace(struct vdr_packet *p, void *work)
{
    _Static_assert(sizeof(struct fit_work) <= 0x18000, "Clock fit scratch");
    struct fit_work *const w = work;
    struct vdr_fit *const r = &p->fit;
    const uint64_t elapsed = ((uint64_t)p->elapsed_hi << 32) | p->elapsed_lo;
    r->duration_ms = elapsed / (p->count_hz / 1000);
    if (!p->count) {
        r->flags = VDR_FIT_SHORT;
        return;
    }
    for (unsigned i = 0; i < FIT_BINS; ++i)
        w->bin[i] = (struct fit_bin){0};
    const double nominal_num = (double)p->vi_hz * 1e9;
    const double nominal_den = p->fields * (double)p->lines * p->line_clocks * p->count_hz;
    const double scale = nominal_num / nominal_den;
    for (unsigned i = 0; i < p->count; ++i) {
        const struct vdr_sample *const row = &p->samples[i];
        if (!row->lo || row->lo > row->hi)
            continue;
        const uint64_t slot = (uint64_t)i * p->step;
        const uint32_t delay = row->opening - (uint32_t)slot;
        if (delay >= p->step)
            continue;
        struct fit_bin *const b = &w->bin[i * FIT_BINS / p->count];
        ++b->count;
        b->t += (slot + delay + (row->aperture & 0xffffu) * 0.5) / p->count_hz;
        b->y += 0.5 * (row->lo + row->hi) * scale - 1e9;
        b->radius += 0.5 * (row->hi - row->lo) * scale;
    }
    double mean = 0, limit = 0, min = DBL_MAX, max = -DBL_MAX;
    unsigned n = 0;
    for (unsigned i = 0; i < FIT_BINS; ++i) {
        struct fit_bin b = w->bin[i];
        if (!b.count)
            continue;
        b.t /= b.count;
        b.y /= b.count;
        b.radius /= b.count;
        mean += b.y;
        limit += b.radius;
        if (b.y < min) min = b.y;
        if (b.y > max) max = b.y;
        w->bin[n++] = b;
    }
    r->bins = n;
    if (!n) {
        r->flags = VDR_FIT_SHORT;
        return;
    }
    mean /= n;
    limit /= n;
    double yy = 0;
    for (unsigned i = 0; i < n; ++i) {
        w->bin[i].y -= mean;
        yy += w->bin[i].y * w->bin[i].y;
    }
    struct candidate best = {.b = mean, .loss = yy, .score = bic(yy, n, 0)};
    const double width = w->bin[n - 1].t - w->bin[0].t;
    if (width < 120 || n < 24)
        r->flags |= VDR_FIT_SHORT;
    if (max - min <= 2 * limit + 1)
        r->flags |= VDR_FIT_FLAT;
    if (!r->flags) {
        unsigned usable = 0;
        for (; usable < FIT_TIMES && times[usable] <= 2 * width; ++usable) {
            struct fit_basis *const basis = &w->basis[usable];
            basis->mean = basis->ss = basis->ys = 0;
            for (unsigned i = 0; i < n; ++i) {
                basis->x[i] = warmup_basis(w->bin[i].t / times[usable]);
                basis->mean += basis->x[i];
            }
            basis->mean /= n;
            for (unsigned i = 0; i < n; ++i) {
                basis->x[i] -= basis->mean;
                basis->ss += basis->x[i] * basis->x[i];
                basis->ys += basis->x[i] * w->bin[i].y;
            }
        }
        const double zero_score = best.score;
        for (unsigned k = 0; k < usable; ++k) {
            const struct fit_basis *const a = &w->basis[k];
            const double a_coeff = a->ys / a->ss;
            const double loss = yy - a_coeff * a->ys;
            const double score = bic(loss, n, 1);
            if (score + 6 < zero_score && score < best.score)
                best = (struct candidate){1, times[k], 0, mean - a_coeff * a->mean, a_coeff, 0, loss, score};
        }
        const double one_score = best.score;
        if (width >= 240) {
            for (unsigned j = 0; j < usable; ++j) {
                const struct fit_basis *const a = &w->basis[j];
                for (unsigned k = j + 1; k < usable; ++k) {
                    if (times[k] < 4 * times[j])
                        continue;
                    const struct fit_basis *const b = &w->basis[k];
                    double xy = 0;
                    for (unsigned i = 0; i < n; ++i)
                        xy += a->x[i] * b->x[i];
                    const double det = a->ss * b->ss - xy * xy;
                    if (det <= a->ss * b->ss * 1e-5)
                        continue;
                    const double a_coeff = (b->ss * a->ys - xy * b->ys) / det;
                    const double b_coeff = (a->ss * b->ys - xy * a->ys) / det;
                    const double loss = yy - a_coeff * a->ys - b_coeff * b->ys;
                    const double score = bic(loss, n, 2);
                    if (score + 6 < one_score && score < best.score)
                        best = (struct candidate){2, times[j], times[k],
                            mean - a_coeff * a->mean - b_coeff * b->mean, a_coeff, b_coeff, loss, score};
                }
            }
        }
    }
    /* A time constant comparable to the measured span leaves the
       extrapolated settled value poorly constrained. */
    if (best.order && width < 2 * (best.t2 ? best.t2 : best.t1))
        r->flags |= VDR_FIT_LIMITED;
    r->order = best.order;
    r->initial_ppb = rounded_ppb(best.b);
    r->settled_ppb = rounded_ppb(best.b + best.a + best.c);
    r->a_ppb = rounded_ppb(best.a);
    r->b_ppb = rounded_ppb(best.c);
    r->tau1_ms = best.t1 * 1000;
    r->tau2_ms = best.t2 * 1000;
    r->rms_ppb = rounded_ppb(fit_sqrt(best.loss / n));
}

enum {
    PUB_DRY_128, PUB_DRY_256, PUB_DMA_128, PUB_DMA_256, PUB_OTHER_PAGE, PUB_SHAPES,
    PUB_SPLIT = PUB_SHAPES, PUB_NEXT_PAGE, REGISTER_SHAPES,
    PUB_DMA_384 = REGISTER_SHAPES, CONT_SHAPES,
    PUB_DRAM = 0, PUB_MEM, PUB_BUSY, PUB_LEN, PUB_FIRST, PUB_LAST, PUB_CUT, PUB_TAPS,
    PUB_STATUS = PUB_TAPS, PUB_IMEM, PUB_VI_WIDTH, PUB_MI_VERSION, PUB_DPC_STATUS,
    PUB_PHASES = 6, PUB_MAX_BYTES = 256, PUB_GUARDS = 16, PUB_MAX_GAP = 160,
    PUB_LONG_BYTES = 3 * DVR_DMA_BYTES,
    PUB_IMEM_ADDR = 0xa4001200, PUB_IMEM_WORDS = 1 + 2 * PUB_GUARDS / 4,
    PUB_LAUNCH_VERSION = 10, PUB_REPLY_VERSION = 11, PUB_WIDTH_VERSION = 12,
    PUB_LOCAL_VERSION = 13, PUB_BEAT_VERSION = 14, PUB_CROSS_VERSION = 15,
    PUB_ADDR_ONLY = PUB_DRY_256, PUB_DPC_STATUS_ADDR = 0xa410000c,
    PUB_NOP = 0, PUB_WRITE_LENGTH = 0xaeb40008, PUB_WRITE_ADDR = 0xaeb40004,
};
static const uint8_t pub_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 24, 32, 40, 64, 96, PUB_MAX_GAP,
};
static const uint8_t pub_long_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 20, 21, 22, 23, 24, 64, 96,
};
static const uint8_t pub_dry_gaps[] = {1, 16, 64};
static const uint8_t pub_other_gaps[] = {1, 2, 16};
struct pub_grid { const uint8_t *gap; unsigned count; };
static const struct pub_grid pub_grid[PUB_SHAPES] = {
    {pub_dry_gaps, sizeof pub_dry_gaps}, {pub_dry_gaps, sizeof pub_dry_gaps},
    {pub_gaps, sizeof pub_gaps}, {pub_long_gaps, sizeof pub_long_gaps},
    {pub_other_gaps, sizeof pub_other_gaps},
};
/* RSP Programmer's Guide, DMA Wait. Compare the two CPU-visible
   busy values with DMEM and untouched IMEM using separate replays.
   The 128-byte dry cohort also covers every displaced-primer cut. */
static const uint8_t release_dry_128[] = {
    1, 43, 44, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, PUB_MAX_GAP,
};
static const uint8_t release_128[] = {1, 43, 44, 45, 46, 47, 48, 49, 50, 51, PUB_MAX_GAP};
static const uint8_t release_256[] = {1, 70, 71, 72, 73, 74, 75, 76, 77, 78, 79, 80, PUB_MAX_GAP};
static const uint8_t release_other[] = {1, 49, 50, 51, 52, 53, 54, 55, 56, PUB_MAX_GAP};
static const uint8_t release_taps[] = {PUB_BUSY, PUB_STATUS, PUB_FIRST, PUB_LAST, PUB_IMEM, PUB_CUT};
static const struct pub_grid release_grid[PUB_SHAPES] = {
    {release_dry_128, sizeof release_dry_128}, {release_256, sizeof release_256},
    {release_128, sizeof release_128}, {release_256, sizeof release_256},
    {release_other, sizeof release_other},
};
static const uint8_t register_gaps[] = {
    1, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 20, 21, 22, 23, 24, 25, 26, 27, PUB_MAX_GAP,
};
static const uint8_t register_page_gaps[] = {22, 23, PUB_MAX_GAP};
static const uint8_t register_taps[] = {PUB_DRAM, PUB_STATUS, PUB_VI_WIDTH, PUB_MI_VERSION, PUB_CUT};
static const struct pub_grid register_grid[REGISTER_SHAPES] = {
    [PUB_DRY_128] = {register_gaps, sizeof register_gaps},
    [PUB_DMA_128] = {register_gaps, sizeof register_gaps},
    [PUB_DMA_256] = {register_gaps, sizeof register_gaps},
    [PUB_SPLIT] = {register_page_gaps, sizeof register_page_gaps},
    [PUB_NEXT_PAGE] = {register_page_gaps, sizeof register_page_gaps},
};
static const uint8_t second_gaps[] = {
    1, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35,
    36, 37, 38, 39, 40, 41, 42, 43, 44, 45, 46, PUB_MAX_GAP,
};
static const uint8_t second_controls[] = {1, 19, 22, 23, 26, 27, 32, 40, 46, PUB_MAX_GAP};
static const uint8_t second_pages[] = {21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, PUB_MAX_GAP};
static const uint8_t third_gaps[] = {
    1, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33,
    46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63,
    64, 65, 66, 67, 68, 69, 70, 71, 72, 73, 74, 75, PUB_MAX_GAP,
};
static const uint8_t continuation_taps[] = {PUB_DRAM, PUB_VI_WIDTH, PUB_MI_VERSION, PUB_CUT};
static const struct pub_grid second_grid[CONT_SHAPES] = {
    [PUB_DRY_128] = {second_gaps, sizeof second_gaps},
    [PUB_DMA_128] = {second_controls, sizeof second_controls},
    [PUB_DMA_256] = {second_gaps, sizeof second_gaps},
    [PUB_SPLIT] = {second_pages, sizeof second_pages},
    [PUB_NEXT_PAGE] = {second_pages, sizeof second_pages},
};
static const struct pub_grid third_grid[CONT_SHAPES] = {
    [PUB_DRY_128] = {third_gaps, sizeof third_gaps},
    [PUB_DMA_384] = {third_gaps, sizeof third_gaps},
};
enum {
    PUB_ROWS = PUB_PHASES * PUB_TAPS * (sizeof pub_gaps + sizeof pub_long_gaps +
                                       2 * sizeof pub_dry_gaps + sizeof pub_other_gaps),
    RELEASE_ROWS = PUB_PHASES * sizeof release_taps * (sizeof release_dry_128 + sizeof release_128 +
                                                      2 * sizeof release_256 + sizeof release_other),
    REGISTER_ROWS = PUB_PHASES * sizeof register_taps * (3 * sizeof register_gaps + 2 * sizeof register_page_gaps),
    SECOND_ROWS = PUB_PHASES * sizeof continuation_taps *
                  (2 * sizeof second_gaps + sizeof second_controls + 2 * sizeof second_pages),
    THIRD_ROWS = PUB_PHASES * sizeof continuation_taps * 2 * sizeof third_gaps,
    ACCU_dvr_pub_source_OFFSET = ACCU_dvr_source_OFFSET,
    ACCU_dvr_pub_source_BYTES = PUB_LONG_BYTES + 2 * PUB_GUARDS,
    ACCU_dvr_pub_prime_OFFSET = ACCU_dvr_pub_source_OFFSET + PUB_GUARDS + 0x800,
    ACCU_dvr_pub_prime_BYTES = 16,
    PUB_OTHER_SOURCE = DVR_SOURCE + 0x800,
    PUB_SKIP = 0x800 - DVR_DMA_BYTES,
    ACCU_dvr_pub_alt_OFFSET = ACCU_dvr_pub_prime_OFFSET - PUB_GUARDS,
    ACCU_dvr_pub_alt_BYTES = DVR_DMA_BYTES + 2 * PUB_GUARDS,
};
static const uint8_t launch_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, PUB_MAX_GAP,
};
static const struct pub_grid launch_grid[] = {
    [PUB_DRY_128] = {launch_gaps, sizeof launch_gaps},
    [PUB_ADDR_ONLY] = {launch_gaps, sizeof launch_gaps},
    [PUB_DMA_128] = {launch_gaps, sizeof launch_gaps},
};
static const uint8_t reply_gaps[] = {
    1, 6, 8, 9, 10, 11, 12, 13, 14, 15, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, PUB_MAX_GAP,
};
static const uint8_t reply_taps[] = {PUB_DRAM, PUB_VI_WIDTH, PUB_DPC_STATUS, PUB_CUT};
static const struct pub_grid reply_grid[] = {
    [PUB_DRY_128] = {reply_gaps, sizeof reply_gaps},
    [PUB_ADDR_ONLY] = {reply_gaps, sizeof reply_gaps},
    [PUB_DMA_128] = {reply_gaps, sizeof reply_gaps},
    [PUB_DMA_256] = {reply_gaps, sizeof reply_gaps},
};
enum { REPLY_ROWS = 4 * PUB_PHASES * sizeof reply_gaps * sizeof reply_taps };
_Static_assert((unsigned)REPLY_ROWS <= PUB_ROWS, "DVR1 DPC reply sweep");
static const uint8_t width_gaps[] = {1, 6, 8, 9, 10, 11, 12, 13, 14, 15, PUB_MAX_GAP};
/* The two dry arms share the original staged descriptor. The timed
   DMA arms vary only the byte count in RD_LEN (RSP Programmer's Guide, p. 84). */
static const uint8_t width_lengths[] = {128, 128, 128, 8, 120, 136};
enum { LOCAL_WIDTHS = 4, LOCAL_STORE = LOCAL_WIDTHS, LOCAL_DMA = 2 * LOCAL_WIDTHS, LOCAL_SHAPES = 3 * LOCAL_WIDTHS };
static const uint8_t local_lengths[LOCAL_WIDTHS] = {8, 120, 128, 136};
static const uint8_t local_taps[] = {PUB_BUSY, PUB_LAST, PUB_IMEM, PUB_CUT};
static const uint8_t local_store_gaps[] = {1};
static const uint8_t local_8[] = {1, 21, 22, 23, 24, 25, 26, 27, PUB_MAX_GAP};
static const uint8_t local_120[] = {1, 40, 41, 42, 43, 44, 45, 46, 47, 48, PUB_MAX_GAP};
static const uint8_t local_128[] = {1, 42, 43, 44, 45, 46, 47, 48, 49, PUB_MAX_GAP};
static const uint8_t local_136[] = {1, 49, 50, 51, 52, 53, 54, 55, 56, PUB_MAX_GAP};
static const struct pub_grid local_grid[LOCAL_SHAPES] = {
    {local_8, sizeof local_8}, {local_120, sizeof local_120},
    {local_128, sizeof local_128}, {local_136, sizeof local_136},
    {local_store_gaps, sizeof local_store_gaps}, {local_store_gaps, sizeof local_store_gaps},
    {local_store_gaps, sizeof local_store_gaps}, {local_store_gaps, sizeof local_store_gaps},
    {local_8, sizeof local_8}, {local_120, sizeof local_120},
    {local_128, sizeof local_128}, {local_136, sizeof local_136},
};
enum {
    LOCAL_ROWS = PUB_PHASES * sizeof local_taps * (LOCAL_WIDTHS * sizeof local_store_gaps +
                 2 * (sizeof local_8 + sizeof local_120 + sizeof local_128 + sizeof local_136)),
};
_Static_assert((unsigned)LOCAL_ROWS <= PUB_ROWS, "DVR1 local release sweep");

/* Each arm also samples gap 1 and the settled gap. Dry arms cover
   every sampled cut at their source alignment. The address store
   uses the same staged address and checks the early and settled cuts. */
enum { BEAT_DRY, BEAT_STORE, BEAT_DMA };
struct beat_arm { uint8_t treatment, length, shift, first, last; };
static const uint8_t beat_taps[] = {PUB_BUSY, PUB_IMEM, PUB_CUT};
static const struct beat_arm beat_short[] = {
    {BEAT_DRY, 128, 0, 20, 35}, {BEAT_DRY, 128, 8, 22, 35},
    {BEAT_STORE, 128, 0, 0, 0}, {BEAT_STORE, 128, 8, 0, 0},
    {BEAT_DMA, 8, 0, 20, 28}, {BEAT_DMA, 16, 0, 20, 31},
    {BEAT_DMA, 24, 0, 22, 33}, {BEAT_DMA, 24, 8, 22, 33},
    {BEAT_DMA, 32, 0, 22, 35}, {BEAT_DMA, 32, 8, 22, 35},
};
static const struct beat_arm beat_long[] = {
    {BEAT_DRY, 128, 0, 37, 62}, {BEAT_DRY, 128, 8, 39, 49},
    {BEAT_STORE, 128, 0, 0, 0}, {BEAT_STORE, 128, 8, 0, 0},
    {BEAT_DMA, 112, 0, 37, 48}, {BEAT_DMA, 120, 0, 39, 49},
    {BEAT_DMA, 120, 8, 39, 49}, {BEAT_DMA, 128, 0, 41, 50},
    {BEAT_DMA, 136, 0, 48, 58}, {BEAT_DMA, 144, 0, 48, 62},
};
static const struct beat_arm cross_arms[] = {
    {BEAT_DRY, 128, 0, 0, 0}, {BEAT_STORE, 128, 0, 0, 0},
    {BEAT_DMA, 32, 0, 0, 0}, {BEAT_DMA, 128, 0, 0, 0},
};
static const uint8_t cross_gaps[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19,
    24, 25, 26, 27, 28, 31, 43, PUB_MAX_GAP,
};
enum { CROSS_ROWS = sizeof cross_arms / sizeof *cross_arms * sizeof cross_gaps * PUB_PHASES * sizeof beat_taps };
_Static_assert((unsigned)CROSS_ROWS <= PUB_ROWS, "DVR1 launch crossing sweep");

static const struct beat_arm *pub_beat_arms(unsigned profile)
{
    if (profile >= DVR_CROSS_FORWARD)
        return cross_arms;
    return profile >= DVR_BEAT_LONG_FORWARD ? beat_long : beat_short;
}

/* Use only the observed widths. Each triplet is indexed by CPU issue
   phase, except the local blocked-return endpoint, which is indexed
   by the RD_LEN offer phase. BUSY and IMEM are separate observations. */
struct beat_timing { uint8_t busy_clear[3], first[3], blocked[3]; };
static const struct beat_timing beat_timing[] = {
    [8 / 8]   = {{24, 24, 25}, {56, 55, 55}, {54, 55, 55}},
    [16 / 8]  = {{24, 24, 25}, {56, 55, 55}, {54, 55, 55}},
    [24 / 8]  = {{26, 25, 26}, {59, 58, 58}, {57, 58, 58}},
    [32 / 8]  = {{27, 27, 28}, {59, 58, 58}, {57, 58, 58}},
    [112 / 8] = {{42, 42, 43}, {74, 73, 73}, {72, 73, 73}},
    [120 / 8] = {{44, 43, 44}, {77, 76, 76}, {75, 76, 76}},
    [128 / 8] = {{45, 45, 46}, {77, 76, 76}, {75, 76, 76}},
    [136 / 8] = {{53, 52, 53}, {84, 83, 84}, {83, 83, 84}},
    [144 / 8] = {{53, 52, 53}, {84, 83, 84}, {83, 83, 84}},
};

_Static_assert(sizeof launch_grid / sizeof *launch_grid * PUB_PHASES * sizeof launch_gaps *
               sizeof continuation_taps <= PUB_ROWS &&
               sizeof width_lengths * PUB_PHASES * sizeof width_gaps * (sizeof continuation_taps - 1) <= PUB_ROWS,
               "DVR1 launch sweeps");
ACCU_SCRATCH_CHECK(dvr_pub_source, ACCU_dvr_pub_source_BYTES, 16);
ACCU_SCRATCH_CHECK(dvr_pub_prime, ACCU_dvr_pub_prime_BYTES, 16);
ACCU_SCRATCH_BEFORE(dvr_pub_source, dvr_pub_prime);
ACCU_SCRATCH_BEFORE(dvr_pub_prime, probe_packet);
ACCU_SCRATCH_CHECK(dvr_pub_alt, ACCU_dvr_pub_alt_BYTES, 16);
ACCU_SCRATCH_BEFORE(dvr_pub_source, dvr_pub_alt);
ACCU_SCRATCH_BEFORE(dvr_pub_alt, probe_packet);

struct pub_plan { uint32_t target, origin, phase, len, prime; };
struct pub_trace {
    uint32_t edge[2], ri, gate[3], offer[2], close[3], value, prime;
};
struct pub_row {
    uint32_t shape, gap, phase, tap, flags;
    struct pub_trace trace;
    uint32_t issue, read_clocks, before_len, end_status, end_dram, end_mem, end_len, end_ri;
    uint32_t before_dram, before_mem;
};
struct pub_packet {
    uint32_t magic, version, stride, profile, count, expected, flags, elapsed;
    uint32_t origin, read_pc, source, local;
    union { uint32_t other_source, idle_dpc_status; };
    uint32_t gate_pc, max_bytes, reserved;
    struct bus before, after;
    struct pub_row row[PUB_ROWS];
};
#define PUB_PACKET (*(volatile struct pub_packet *)UncachedAddr(ACCU_SCRATCH(probe_packet)))
_Static_assert(sizeof PUB_PACKET <= ACCU_probe_packet_BYTES && offsetof(struct pub_packet, row) == 128 &&
               RELEASE_ROWS <= PUB_ROWS && REGISTER_ROWS <= PUB_ROWS &&
               SECOND_ROWS <= PUB_ROWS && THIRD_ROWS <= PUB_ROWS &&
               sizeof(struct pub_row) == 112 && sizeof(struct pub_trace) == 52 &&
               offsetof(struct pub_trace, gate) == DVR_PUB_GATE &&
               offsetof(struct pub_trace, offer) == DVR_PUB_OFFER &&
               offsetof(struct pub_trace, close) == DVR_PUB_CLOSE &&
               offsetof(struct pub_trace, prime) == DVR_PUB_PRIME &&
               offsetof(struct pub_plan, prime) == DVR_PUB_PLAN_PRIME &&
               DVR_DEST + PUB_LONG_BYTES + PUB_GUARDS <= 0x1000, "DVR1 SP publication layout");

extern const uint32_t dvr_pub_image[], dvr_pub_gate[], dvr_pub_head_end[], dvr_pub_read[], dvr_pub_end[];
extern const uint32_t dvr_pub_return[], dvr_pub_audit[];
typedef void pub_worker(volatile struct pub_trace *, const struct pub_plan *);
static volatile uint32_t *const pub_imem = (void *)PUB_IMEM_ADDR;
static const volatile uint32_t *const pub_dpc_status = (void *)PUB_DPC_STATUS_ADDR;

static unsigned pub_length(unsigned shape)
{
    if (shape == PUB_DMA_384)
        return PUB_LONG_BYTES;
    return shape == PUB_DRY_256 || shape == PUB_DMA_256 || shape >= PUB_SPLIT ? PUB_MAX_BYTES : DVR_DMA_BYTES;
}

static unsigned pub_transfer_bytes(unsigned version, unsigned shape)
{
    if (version == PUB_LOCAL_VERSION)
        return local_lengths[shape % LOCAL_WIDTHS];
    if (version == PUB_WIDTH_VERSION)
        return width_lengths[shape];
    return version >= PUB_LAUNCH_VERSION && shape == PUB_ADDR_ONLY ? DVR_DMA_BYTES : pub_length(shape);
}

static uint32_t pub_target(unsigned tap, unsigned length)
{
    static const uint32_t targets[] = {
        [PUB_DRAM] = 0xa4040004, [PUB_MEM] = 0xa4040000, [PUB_BUSY] = 0xa4040018,
        [PUB_LEN] = 0xa4040008, [PUB_FIRST] = 0xa4000000 + DVR_DEST, [PUB_CUT] = 0xa4040004,
        [PUB_STATUS] = 0xa4040010, [PUB_IMEM] = PUB_IMEM_ADDR,
        [PUB_VI_WIDTH] = 0xa4400008, [PUB_MI_VERSION] = 0xa4300004, [PUB_DPC_STATUS] = PUB_DPC_STATUS_ADDR,
    };
    return tap == PUB_LAST ? 0xa4000000 + DVR_DEST + length - 4 : targets[tap];
}

static void pub_install(uint32_t *image, size_t bytes, uint32_t command, unsigned gap, unsigned tap, bool audit)
{
    const size_t head = 4 * (dvr_pub_head_end - dvr_pub_image);
    memcpy(image, dvr_pub_image, head);
    memset((uint8_t *)image + head, 0, DVR_DEMAND - head);
    memcpy((uint8_t *)image + DVR_DEMAND, dvr_pub_read, bytes - DVR_DEMAND);
    const size_t read = DVR_DEMAND / 4;
    const size_t offer = read - gap;
    image[offer - 4] = 0x40084800; /* mfc0 t0, Count */
    image[offer - 1] = 0x40094800; /* mfc0 t1, Count */
    image[offer] = command;
    if (tap == PUB_CUT) {
        image[read] = 0x40024800; /* mfc0 v0, Count */
        image[read + 1] = 0;     /* No load use in the issue-only replay. */
    }
    if (audit) {
        const size_t slot = read + (dvr_pub_return - dvr_pub_read);
        image[slot] = 0x10000000 | ((dvr_pub_audit - dvr_pub_return - 1) & 0xffff);
        image[slot + 1] = 0;
    }
    accu_install_code(ACCU_SCRATCH(dvr_code), image, bytes);
}

static unsigned pub_emit_phase(const volatile struct pub_trace *t, uint32_t origin)
{
    return 2 * ((t->gate[2] - origin) % 3) + (t->gate[1] - t->gate[0] - 1);
}

static bool pub_stamp_times(const volatile struct pub_trace *t, int32_t *offer, int32_t *close)
{
    const volatile uint32_t *const gate = t->gate;
    const uint32_t gate_half = gate[1] - gate[0] - 1;
    const uint32_t offer_half = 2 - (t->offer[1] - t->offer[0]);
    const uint32_t close_half = t->close[1] - t->close[0] - 1;
    if (gate_half > 1 || offer_half > 1 || close_half > 1 ||
        gate[2] - gate[0] != 4 || t->close[2] - t->close[0] != 3 ||
        t->offer[1] - gate[2] > 128 || t->close[0] - gate[2] > 1024)
        return false;
    *offer = 2 * (t->offer[1] - gate[2]) + offer_half - gate_half + 1;
    *close = 2 * (t->close[0] - gate[2]) + close_half - gate_half;
    return true;
}

/* Prepare a working cursor that is distinct from the end of the timed
   transfer. Every visit gets the same predecessor before the BANK gate. */
static bool pub_launch_seed(uint32_t source)
{
    uint32_t status, drain[2];
    dvr_sp[0] = DVR_DEST - 8;
    dvr_sp[1] = source - 8;
    dvr_sp[2] = 7;
    return dvr_drain(&status, drain) && (status & SP_STATUS_HALTED) &&
           dvr_sp[0] == DVR_DEST && dvr_sp[1] == source && dvr_sp[2] == 0xff8u &&
           dvr_dmem[-2] == seed(source - 8) && dvr_dmem[-1] == seed(source - 4);
}

/* Consume the staged descriptor after the dry guards have checked that
   the timed store did not launch. Leave no staged transfer for the next visit. */
static bool pub_launch_verify(uint32_t source, uint32_t expected_status)
{
    uint32_t status, drain[2];
    dvr_sp[2] = DVR_DMA_BYTES - 1;
    if (!dvr_drain(&status, drain) || status != expected_status ||
        dvr_sp[0] != DVR_DEST + DVR_DMA_BYTES || dvr_sp[1] != source + DVR_DMA_BYTES ||
        dvr_sp[2] != 0xff8u || dvr_sp[5] || dvr_sp[6])
        return false;
    for (unsigned i = 0; i < DVR_DMA_BYTES / 4; ++i)
        if (dvr_dmem[i] != seed(source + 4 * i))
            return false;
    return true;
}

static void pub_measure(volatile struct pub_packet *p, unsigned shape, unsigned gap, unsigned phase,
                        unsigned tap, uint32_t *image, size_t bytes)
{
    const unsigned version = p->version;
    const struct beat_arm *const beat = version >= PUB_BEAT_VERSION ? &pub_beat_arms(p->profile)[shape] : NULL;
    const bool local = version == PUB_LOCAL_VERSION || beat;
    const bool launch = version >= PUB_LAUNCH_VERSION;
    const bool registers = p->version >= 7;
    const bool dma = beat ? beat->treatment == BEAT_DMA : shape >= (local ? LOCAL_DMA : PUB_DMA_128);
    const bool address_only = beat ? beat->treatment == BEAT_STORE :
                              local ? shape >= LOCAL_STORE && !dma : launch && shape == PUB_ADDR_ONLY;
    const unsigned length = beat ? beat->length : pub_transfer_bytes(version, shape);
    const uint32_t source = DVR_SOURCE + (beat ? beat->shift : 0);
    const unsigned words = (p->max_bytes + 2 * PUB_GUARDS) / 4;
    const unsigned skip = !local && shape == PUB_NEXT_PAGE ? PUB_SKIP : 0;
    const uint32_t descriptor = !launch && (shape == PUB_SPLIT || shape == PUB_NEXT_PAGE) ?
                                (skip << 20) | 0x1000 | (DVR_DMA_BYTES - 1) : length - 1;
    const unsigned gate_to_read = DVR_DEMAND / 4 - (dvr_pub_gate - dvr_pub_image);
    const uint32_t prime = !launch && shape == PUB_OTHER_PAGE ? PUB_OTHER_SOURCE : DVR_SOURCE;
    const struct pub_plan plan = {pub_target(tap, length), p->origin, (phase + 6 - gate_to_read % 6) % 6,
                                  address_only ? source : descriptor, 0xa0000000 | prime};
    volatile struct pub_row *const r = &p->row[p->count++];
    *r = (struct pub_row){.shape = shape, .gap = gap, .phase = phase, .tap = tap};
    if (launch && !pub_launch_seed(source)) {
        p->flags |= BAD_SETUP;
        r->flags |= BAD_SETUP;
        return;
    }
    volatile uint32_t *const guarded = dvr_dmem - PUB_GUARDS / 4;
    for (unsigned i = 0; i < words; ++i)
        guarded[i] = DVR_SENTINEL ^ (i - PUB_GUARDS / 4);
    dvr_sp[0] = DVR_DEST;
    dvr_sp[1] = source;
    /* The programming writes select the next descriptor. Idle reads
       still expose the previous working cursor if no DMA is started. */
    r->before_dram = dvr_sp[1];
    r->before_mem = dvr_sp[0];
    r->before_len = dvr_sp[2];
    const uint32_t before_status = registers ? dvr_sp[4] : 0;
    pub_install(image, bytes, dma ? PUB_WRITE_LENGTH : address_only ? PUB_WRITE_ADDR : PUB_NOP, gap, tap, registers);
    ((pub_worker *)ACCU_SCRATCH(dvr_code))(&r->trace, &plan);

    const volatile struct pub_trace *const t = &r->trace;
    int32_t offer, close;
    if (!pub_stamp_times(t, &offer, &close) ||
        pub_emit_phase(t, p->origin) != plan.phase || offer != (int32_t)(gate_to_read - gap) ||
        t->edge[1] - t->edge[0] > 80 || t->gate[2] - t->edge[1] < 384 || t->gate[2] - t->edge[1] > 512 ||
        !(t->ri & BANK) || ((t->ri ^ p->before.ri) & ~BANK) || t->prime != seed(prime))
        r->flags |= BAD_PHASE;
    /* The stock quiet NTSC BANK interval is about 986 Count. The local
       load can hold through the last parcel, past the register cut. */
    if (launch && t->close[2] - t->edge[0] > (local ? 768u : 576u))
        r->flags |= BAD_PHASE;
    uint32_t drain[2];
    if (!dvr_drain(&r->end_status, drain)) {
        r->flags |= BAD_SETUP;
        p->flags |= r->flags;
        return;
    }
    r->end_dram = dvr_sp[1];
    r->end_mem = dvr_sp[0];
    r->end_len = dvr_sp[2];
    r->end_ri = *ri;
    const unsigned transferred = dma ? length : 0;
    if (!(r->end_status & 1) || dvr_sp[5] || dvr_sp[6] || r->end_ri != t->ri ||
        r->end_dram != (dma ? source + transferred + skip : r->before_dram) ||
        r->end_mem != (dma ? DVR_DEST + transferred : r->before_mem) ||
        r->end_len != (dma ? (skip << 20) | 0xff8u : r->before_len))
        r->flags |= BAD_BACKING;
    if (version == 6 && r->end_status != p->reserved)
        r->flags |= BAD_BACKING;
    if (version == 6 || local) {
        for (unsigned i = 0; i < PUB_IMEM_WORDS; ++i)
            if ((pub_imem - PUB_GUARDS / 4)[i] != seed(PUB_IMEM_ADDR - PUB_GUARDS + 4 * i))
                r->flags |= BAD_BACKING;
    }
    if (registers) {
        if (r->end_status != before_status || *mwb_pending != p->before.busy || vi[2] != p->reserved)
            r->flags |= BAD_BACKING;
        /* The audited return writes its tag delta in the unscored issue
           field. Retain it in place of the unused dry MEM cursor. */
        r->before_mem = r->issue;
        if (r->issue)
            r->flags |= BAD_TAG;
    }
    for (unsigned i = 0; i < words; ++i) {
        const unsigned offset = 4 * i - PUB_GUARDS;
        const uint32_t sentinel = DVR_SENTINEL ^ (i - PUB_GUARDS / 4);
        const unsigned address = source + offset + (offset >= DVR_DMA_BYTES ? skip : 0);
        if (guarded[i] != (offset < transferred ? seed(address) : sentinel))
            r->flags |= BAD_BACKING;
    }
    if (launch && !dma && !pub_launch_verify(source, before_status))
        r->flags |= BAD_BACKING;
    p->flags |= r->flags;
}

static bool pub_second_parcel(const volatile struct pub_row *r)
{
    return (r->shape == PUB_DMA_256 || r->shape >= PUB_SPLIT) &&
           (r->gap >= 23 || (r->gap == 22 && r->phase % 3 == 1));
}

static bool pub_third_parcel(const volatile struct pub_row *r)
{
    return r->shape == PUB_DMA_384 && (r->gap >= 52 || (r->gap == 51 && r->phase % 3 != 2));
}

static uint32_t pub_expected_value(const volatile struct pub_row *r, unsigned version, uint32_t width)
{
    const bool dry = r->shape < (version == PUB_LOCAL_VERSION ? LOCAL_DMA : PUB_DMA_128);
    const unsigned length = pub_transfer_bytes(version, r->shape);
    const unsigned cursor = DVR_DMA_BYTES * (1 + pub_second_parcel(r) + pub_third_parcel(r));
    switch (r->tap) {
    case PUB_DRAM:
        return dry ? r->before_dram : DVR_SOURCE + cursor + (r->shape == PUB_NEXT_PAGE ? PUB_SKIP : 0);
    case PUB_MEM:
        return dry ? r->before_mem : DVR_DEST + cursor;
    case PUB_BUSY:
    case PUB_STATUS:
        if (version == PUB_LOCAL_VERSION)
            return !dry && r->gap < beat_timing[length / 8].busy_clear[r->phase % 3];
        if (version == 7)
            return r->end_status | (!dry && r->gap != PUB_MAX_GAP ? SP_STATUS_DMA_BUSY : 0);
        if (version == 6) {
            /* CPU taps see terminal BUSY release at the same cuts where
               DMEM and untouched IMEM regain the dry read span. */
            static const uint8_t release_gap[][3] = {{45, 45, 46}, {74, 73, 74}, {53, 52, 53}};
            const bool busy = !dry && r->gap < release_gap[r->shape - PUB_DMA_128][r->phase % 3];
            return r->tap == PUB_BUSY ? busy : r->end_status | (busy ? SP_STATUS_DMA_BUSY : 0);
        }
        return !dry && r->gap <= (length == DVR_DMA_BYTES ? 40u : 64u);
    case PUB_IMEM:
        return seed(PUB_IMEM_ADDR);
    case PUB_VI_WIDTH:
        return width;
    case PUB_MI_VERSION:
        return 0x02020102;
    case PUB_LEN:
        if (dry)
            return r->before_len;
        return cursor == length ? 0xff8u : 0x78u;
    default: {
        const unsigned offset = r->tap == PUB_FIRST ? 0 : length - 4;
        return dry ? DVR_SENTINEL ^ (offset / 4) : seed(DVR_SOURCE + offset);
    }
    }
}

static int32_t pub_register_idle(const volatile struct pub_row *r)
{
    return r->tap == PUB_MI_VERSION ? 14 - (r->phase % 3 == 2) : 24 + (r->phase % 3 == 1);
}

static unsigned pub_mi_store_delay(unsigned gap, unsigned phase)
{
    static const uint8_t early[][3] = {
        [1] = {9, 8, 9}, [2] = {7, 8, 8}, [3] = {6, 6, 8}, [4] = {6, 5, 6},
        [5] = {4, 5, 5}, [6] = {3, 3, 5}, [7] = {3, 2, 3},
        [8] = {1, 2, 2}, [9] = {0, 0, 2},
    };
    return gap < sizeof early / sizeof *early ? early[gap][phase] : 0;
}

static int32_t pub_first_register_clocks(int32_t gap, unsigned phase)
{
    static const uint8_t overlap[][3] = {
        {27, 28, 27}, {27, 28, 27}, {29, 29, 27}, {29, 28, 28},
        {27, 28, 27}, {26, 26, 27}, {26, 25, 25},
    };
    const unsigned offer_phase = (phase + 3 - gap % 3) % 3;
    if (gap <= 6)
        return 33 + (offer_phase != 0) - gap;
    if (gap <= 13)
        return overlap[gap - 7][phase];
    return 24 + (phase == 1);
}

/* Gap 7 through 9, indexed by transfer size and read phase. */
static const uint8_t pub_local_overlap[][3][3] = {
    {{71, 71, 70}, {71, 71, 70}, {66, 67, 70}},
    {{99, 100, 99}, {99, 100, 99}, {95, 95, 99}},
};

static int32_t pub_expected_clocks(const volatile struct pub_row *r, unsigned version)
{
    const unsigned phase = r->phase % 3;
    const int32_t gap = r->gap;
    const unsigned offer_phase = (phase + 3 - gap % 3) % 3;
    const bool local = r->tap == PUB_FIRST || r->tap == PUB_LAST || r->tap == PUB_IMEM;
    const int32_t idle = 24 + (phase == 1) + 6 * local;
    if (r->tap == PUB_MI_VERSION)
        return pub_register_idle(r) + (r->shape >= PUB_DMA_128 ? pub_mi_store_delay(gap, phase) : 0);
    if (r->shape < PUB_DMA_128)
        return idle;
    if (!local) {
        if (gap <= 13)
            return pub_first_register_clocks(gap, phase);
        if (version == PUB_LOCAL_VERSION)
            return idle;
        if (version >= 7) {
            static const uint8_t second_tail[][3] = {{5, 4, 3}, {5, 3, 4}, {3, 3, 3}, {2, 1, 3}, {2, 0, 1}};
            static const uint8_t third_tail[][3] = {
                {3, 4, 3}, {5, 4, 4}, {3, 3, 4}, {3, 1, 3}, {2, 1, 1}, {0, 0, 1},
            };
            if (gap <= (version == 8 ? 31 : 27) && pub_second_parcel(r))
                return idle + (gap < 27 ? 3 : second_tail[gap - 27][phase]);
            if (gap <= 60 && pub_third_parcel(r))
                return idle + (gap < 55 ? 3 : third_tail[gap - 55][phase]);
            return idle;
        }
        return idle + 3 * (gap <= 24 && pub_second_parcel(r));
    }

    /* DMEM return follows the offer-relative delivery schedule until
       it reaches the idle load floor. Three intermediate gaps have
       their own phase-dependent return clocks. */
    static const uint8_t delivery[][2][3] = {
        {{77, 77, 78}, {75, 76, 76}},
        {{105, 106, 106}, {104, 104, 105}},
        {{84, 85, 85}, {83, 83, 84}},
    };
    const unsigned shape = r->shape - PUB_DMA_128;
    if (shape < 2 && gap >= 7 && gap <= 9)
        return pub_local_overlap[shape][gap - 7][phase];
    const int32_t blocked = delivery[shape][gap > 6][offer_phase] - gap;
    return blocked > idle ? blocked : idle;
}

static int32_t pub_launch_clocks(const volatile struct pub_row *r, unsigned version)
{
    if (r->shape != PUB_ADDR_ONLY)
        return pub_expected_clocks(r, version == PUB_REPLY_VERSION ? 8 : PUB_LAUNCH_VERSION);
    const int32_t idle = pub_register_idle(r);
    const unsigned phase = r->phase % 3;
    if (r->tap == PUB_MI_VERSION)
        return idle + pub_mi_store_delay(r->gap, phase);
    /* The same-device address write holds both external ports through
       the first response window. The RD_LEN arm adds three clocks here. */
    const unsigned offer_phase = (phase + 3 - r->gap % 3) % 3;
    const int32_t blocked = 30 + (offer_phase != 0) - (int32_t)r->gap;
    return blocked > idle ? blocked : idle;
}

static int32_t pub_local_clocks(const volatile struct pub_row *r, const struct beat_arm *arm)
{
    const unsigned phase = r->phase % 3;
    const bool local = r->tap == PUB_LAST || r->tap == PUB_IMEM;
    const int32_t idle = 24 + (phase == 1) + 6 * local;
    const unsigned treatment = arm ? arm->treatment :
                               r->shape < LOCAL_STORE ? BEAT_DRY : r->shape < LOCAL_DMA ? BEAT_STORE : BEAT_DMA;
    if (treatment == BEAT_DRY)
        return idle;
    if (treatment == BEAT_STORE) {
        static const uint8_t store_delay[] = {6, 4, 6};
        return idle + (r->gap == 1 ? store_delay[phase] : 0);
    }
    if (!local)
        return idle + (r->gap == 1 ? 9 - 2 * (phase == 1) : 0);

    /* The gap-one response and later blocked returns have separate
       apertures. Reconstruct the later floor from the offer phase. */
    const unsigned length = arm ? arm->length : local_lengths[r->shape % LOCAL_WIDTHS];
    const struct beat_timing *const timing = &beat_timing[length / 8];
    if (r->gap == 1)
        return timing->first[phase];
    const unsigned offer_phase = (phase + 3 - r->gap % 3) % 3;
    const int32_t blocked = (int32_t)timing->blocked[offer_phase] - (int32_t)r->gap;
    return blocked > idle ? blocked : idle;
}

static int32_t pub_cross_clocks(const volatile struct pub_row *r, const struct beat_arm *arm)
{
    const unsigned phase = r->phase % 3;
    const int32_t gap = r->gap;
    const unsigned offer_phase = (phase + 3 - gap % 3) % 3;
    const bool imem = r->tap == PUB_IMEM;
    const int32_t idle = 24 + (phase == 1) + 6 * imem;
    if (arm->treatment == BEAT_DRY)
        return idle;
    if (arm->treatment == BEAT_STORE) {
        const int32_t blocked = 30 + (offer_phase != 0) + 6 * imem - gap;
        return blocked > idle ? blocked : idle;
    }
    if (!imem)
        return pub_first_register_clocks(gap, phase);

    /* The two qualified lengths have the same crossing with endpoints
       18 clocks apart. After gap 9 the established release floor applies. */
    const struct beat_timing *const timing = &beat_timing[arm->length / 8];
    if (gap <= 6)
        return timing->blocked[offer_phase] + 2 - (offer_phase == 1) - gap;
    if (gap <= 9)
        return pub_local_overlap[0][gap - 7][phase] - (arm->length == 32 ? 18 : 0);
    return pub_local_clocks(r, arm);
}

static void pub_score(struct accu_result *result, volatile struct pub_packet *p)
{
    struct pub_age { uint16_t lo, hi; } ages[PUB_PHASES][PUB_MAX_GAP + 1] = {0};
    const unsigned version = p->version;
    const bool beat = version >= PUB_BEAT_VERSION;
    const bool local = version == PUB_LOCAL_VERSION;
    const bool reply = version == PUB_REPLY_VERSION;
    const bool launch = version >= PUB_LAUNCH_VERSION;
    const bool registers = p->version == 7 || p->version == 8;
    const unsigned taps = beat ? sizeof beat_taps : local ? sizeof local_taps : reply ? sizeof reply_taps :
                          version == PUB_WIDTH_VERSION ? sizeof continuation_taps - 1 :
                          launch || version == 8 ? sizeof continuation_taps :
                          registers ? sizeof register_taps : p->version == 6 ? sizeof release_taps : PUB_TAPS;
    const bool reverse = p->profile & 1;
    accu_exact(result, 0, 0);
    for (unsigned i = 0; i < p->count; i += taps) {
        volatile struct pub_row *const group = &p->row[i];
        const volatile struct pub_row *const cut = &group[reverse ? 0 : taps - 1];
        int32_t offer, close;
        if (!pub_stamp_times(&cut->trace, &offer, &close) || cut->trace.close[0] - cut->trace.value != 1) {
            p->flags |= BAD_PHASE;
            continue;
        }
        const int32_t issue = close - offer - 2;
        dvr_score_clocks(result, issue, cut->gap);
        for (unsigned j = 0; j < taps; ++j) {
            volatile struct pub_row *const r = &group[j];
            const volatile struct pub_trace *const t = &r->trace;
            const uint32_t youngest = t->gate[2] - t->edge[1], oldest = t->gate[2] - t->edge[0];
            struct pub_age *const age = &ages[r->phase][r->gap];
            if (youngest > age->lo)
                age->lo = youngest;
            if (!age->hi || oldest < age->hi)
                age->hi = oldest;
            if (age->lo > age->hi ||
                t->ri != cut->trace.ri || !pub_stamp_times(t, &offer, &close)) {
                r->flags |= BAD_PHASE;
                p->flags |= BAD_PHASE;
                continue;
            }
            r->issue = issue;
            r->read_clocks = close - offer - issue;
            if (r->tap != PUB_CUT) {
                const struct beat_arm *const arm = beat ? &pub_beat_arms(p->profile)[r->shape] : NULL;
                const uint32_t value = arm && r->tap == PUB_BUSY ?
                                       arm->treatment == BEAT_DMA &&
                                           r->gap < beat_timing[arm->length / 8].busy_clear[r->phase % 3] :
                                       r->tap == PUB_DPC_STATUS ? p->idle_dpc_status :
                                       pub_expected_value(r, p->version, p->reserved);
                if (t->value != value) {
                    r->flags |= BAD_BACKING;
                    p->flags |= BAD_BACKING;
                }
                const int32_t expected = version == PUB_CROSS_VERSION ? pub_cross_clocks(r, arm) :
                                         local || beat ? pub_local_clocks(r, arm) :
                                         launch ? pub_launch_clocks(r, version) : pub_expected_clocks(r, version);
                if (r->read_clocks != (uint32_t)expected)
                    r->flags |= BAD_TIMING;
                dvr_score_clocks(result, r->read_clocks, expected);
                /* The exact dry span is checked independently, so the
                   absolute verdict also checks this signed contrast. */
                if (registers)
                    r->before_len = (int32_t)r->read_clocks - pub_register_idle(r);
            }
        }
    }
    if (p->flags)
        accu_exact(result, p->flags, 0);
    else if (accu_outside(result))
        p->flags |= BAD_TIMING;
}

static void pub_capture(struct accu_result *result)
{
    volatile struct pub_packet *const p = &PUB_PACKET;
    p->elapsed = TICKS_READ() - p->elapsed;
    if (p->count != p->expected)
        p->flags |= BAD_SETUP;
    if (result->kind != ACCU_FAULT) {
        if (p->flags)
            accu_exact(result, p->flags, 0);
        else
            pub_score(result, p);
    }
    accu_probe_capture(MWB_ID, ACCU_SCRATCH(probe_packet),
                       offsetof(struct pub_packet, row) + p->count * sizeof *p->row);
}

static void dvr_publication_run(struct accu_result *result, unsigned profile)
{
    const bool cross = profile >= DVR_CROSS_FORWARD;
    const bool beat = profile >= DVR_BEAT_FORWARD;
    const struct beat_arm *const arms = beat ? pub_beat_arms(profile) : NULL;
    const unsigned beat_shapes = cross ? sizeof cross_arms / sizeof *cross_arms : profile >= DVR_BEAT_LONG_FORWARD ?
                                 sizeof beat_long / sizeof *beat_long : sizeof beat_short / sizeof *beat_short;
    const bool local = profile == DVR_LOCAL_FORWARD || profile == DVR_LOCAL_REVERSE;
    const bool reply = profile == DVR_REPLY_FORWARD || profile == DVR_REPLY_REVERSE;
    const bool width = profile == DVR_WIDTH_FORWARD || profile == DVR_WIDTH_REVERSE;
    const bool launch = width || profile == DVR_LAUNCH_FORWARD || profile == DVR_LAUNCH_REVERSE;
    const bool registers = profile >= DVR_REGISTER_FORWARD;
    const bool continuation = profile >= DVR_CONT_FORWARD && profile <= DVR_THIRD_REVERSE;
    const bool third = profile == DVR_THIRD_FORWARD || profile == DVR_THIRD_REVERSE;
    const bool release = profile == DVR_RELEASE_FORWARD || profile == DVR_RELEASE_REVERSE;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(probe_packet), sizeof PUB_PACKET);
    if (!accu_probe_claim_sp_video(result) || !accu_probe_quiet_ntsc_video()) {
        accu_exact(result, BAD_SETUP, 0);
        return;
    }
    volatile struct pub_packet *const p = &PUB_PACKET;
    memset((void *)p, 0, offsetof(struct pub_packet, row));
    p->magic = DVR_MAGIC;
    p->version = cross ? PUB_CROSS_VERSION : beat ? PUB_BEAT_VERSION : local ? PUB_LOCAL_VERSION :
                 width ? PUB_WIDTH_VERSION : reply ? PUB_REPLY_VERSION : launch ? PUB_LAUNCH_VERSION :
                 continuation ? 8 : registers ? 7 : release ? 6 : 5;
    p->stride = sizeof *p->row;
    p->profile = profile;
    p->expected = cross ? CROSS_ROWS : beat ? 0 : local ? LOCAL_ROWS :
                  width ? sizeof width_lengths * sizeof width_gaps * PUB_PHASES * (sizeof continuation_taps - 1) :
                  reply ? REPLY_ROWS :
                  launch ? (sizeof launch_grid / sizeof *launch_grid) * sizeof launch_gaps *
                           PUB_PHASES * sizeof continuation_taps :
                  third ? THIRD_ROWS : continuation ? SECOND_ROWS : registers ? REGISTER_ROWS :
                  release ? RELEASE_ROWS : PUB_ROWS;
    if (beat && !cross)
        for (unsigned i = 0; i < beat_shapes; ++i) {
            const unsigned dense = arms[i].first ? arms[i].last - arms[i].first + 1 : 0;
            p->expected += (dense + 2) * PUB_PHASES * sizeof beat_taps;
        }
    p->elapsed = TICKS_READ();
    p->read_pc = HCM_CODE + DVR_DEMAND;
    p->source = DVR_SOURCE;
    p->local = DVR_DEST;
    p->other_source = PUB_OTHER_SOURCE;
    p->gate_pc = HCM_CODE + 4 * (dvr_pub_gate - dvr_pub_image);
    p->max_bytes = third ? PUB_LONG_BYTES : PUB_MAX_BYTES;
    accu_after_cleanup(pub_capture);

    uint32_t origin;
    const size_t bytes = DVR_DEMAND + 4 * (dvr_pub_end - dvr_pub_read);
    if (p->expected > PUB_ROWS || bytes > DVR_CODE_BYTES || !accu_guard_rcp_origin(&origin)) {
        p->flags = BAD_SETUP;
        return;
    }
    p->origin = origin;
    p->before = snapshot();
    if (!quiet(&p->before)) {
        p->flags = BAD_SETUP;
        return;
    }
    if (reply)
        p->idle_dpc_status = *pub_dpc_status;
    const unsigned source_bytes = p->max_bytes + 2 * PUB_GUARDS;
    data_cache_hit_writeback_invalidate(ACCU_SCRATCH(dvr_pub_source), source_bytes);
    volatile uint32_t *const source = UncachedAddr(ACCU_SCRATCH(dvr_pub_source));
    const unsigned other_addr = registers ? PUB_OTHER_SOURCE - PUB_GUARDS : PUB_OTHER_SOURCE;
    const unsigned other_words = registers ? ACCU_dvr_pub_alt_BYTES / 4 : 1;
    volatile uint32_t *const other = (void *)(uintptr_t)(0xa0000000u | other_addr);
    data_cache_hit_writeback_invalidate(CachedAddr(other), other_words * 4);
    for (unsigned i = 0; i < source_bytes / 4; ++i)
        source[i] = seed(DVR_SOURCE - PUB_GUARDS + 4 * i);
    for (unsigned i = 0; i < other_words; ++i)
        other[i] = seed(other_addr + 4 * i);

    if (registers) {
        p->reserved = vi[2];
        /* This slot carries MI pending after the idle bus check. */
        p->before.busy = *mwb_pending;
    } else if (release) {
        p->reserved = dvr_sp[4];
    }
    if (release || local || beat)
        for (unsigned i = 0; i < PUB_IMEM_WORDS; ++i)
            (pub_imem - PUB_GUARDS / 4)[i] = seed(PUB_IMEM_ADDR - PUB_GUARDS + 4 * i);
    const bool reverse = profile & 1;
    const struct pub_grid *const grid = local ? local_grid : reply ? reply_grid : launch ? launch_grid : third ? third_grid :
                                       continuation ? second_grid : registers ? register_grid :
                                       release ? release_grid : pub_grid;
    const uint8_t *const tap_ids = beat ? beat_taps : local ? local_taps : reply ? reply_taps :
                                   launch || continuation ? continuation_taps + width :
                                   registers ? register_taps : release ? release_taps : NULL;
    const unsigned taps = beat ? sizeof beat_taps : local ? sizeof local_taps : reply ? sizeof reply_taps :
                          launch || continuation ? sizeof continuation_taps - width :
                          registers ? sizeof register_taps : release ? sizeof release_taps : PUB_TAPS;
    const unsigned shapes = beat ? beat_shapes : local ? LOCAL_SHAPES :
                            width ? sizeof width_lengths : reply ? sizeof reply_grid / sizeof *reply_grid :
                            launch ? sizeof launch_grid / sizeof *launch_grid :
                            continuation ? CONT_SHAPES : registers ? REGISTER_SHAPES : PUB_SHAPES;
    uint32_t image[DVR_CODE_BYTES / sizeof(uint32_t)];
    for (unsigned i = 0; i < shapes && !(p->flags & BAD_SETUP); ++i) {
        const unsigned shape = reverse ? shapes - 1 - i : i;
        const uint8_t *const gaps = cross ? cross_gaps : beat ? NULL : width ? width_gaps : grid[shape].gap;
        const unsigned count = cross ? sizeof cross_gaps :
                               beat ? (arms[shape].first ? arms[shape].last - arms[shape].first + 3 : 2) :
                               width ? sizeof width_gaps : grid[shape].count;
        const unsigned rows = count * PUB_PHASES * taps;
        for (unsigned j = 0; j < rows && !(p->flags & BAD_SETUP); ++j) {
            const unsigned k = reverse ? rows - 1 - j : j;
            const unsigned tap = tap_ids ? tap_ids[k % taps] : k % taps;
            const unsigned g = k / (PUB_PHASES * taps);
            const unsigned gap = gaps ? gaps[g] : g == 0 ? 1 : g + 1 == count ? PUB_MAX_GAP :
                                                arms[shape].first + g - 1;
            pub_measure(p, shape, gap, k / taps % PUB_PHASES,
                        tap, image, bytes);
        }
    }
    p->after = snapshot();
    if (!quiet(&p->after) || ((p->before.ri ^ p->after.ri) & ~BANK))
        p->flags |= BAD_SETUP;
    if (reply && *pub_dpc_status != p->idle_dpc_status)
        p->flags |= BAD_BACKING;
    if (registers) {
        p->after.busy = *mwb_pending;
        if (p->after.busy != p->before.busy)
            p->flags |= BAD_SETUP;
    }
    for (unsigned i = 0; i < source_bytes / 4; ++i)
        if (source[i] != seed(DVR_SOURCE - PUB_GUARDS + 4 * i))
            p->flags |= BAD_BACKING;
    for (unsigned i = 0; i < other_words; ++i)
        if (other[i] != seed(other_addr + 4 * i))
            p->flags |= BAD_BACKING;
}

#undef PUB_PACKET

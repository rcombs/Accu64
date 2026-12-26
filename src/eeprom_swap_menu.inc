/* Cartridge-swap view and its private EEPROM dispatch. Shares the main UI helpers. */
#include "cart_swap.h"
#include "si/eeprom_timing.h"

static uint8_t eeprom_cart_header[ACCU_CART_HEADER_BYTES] __attribute__((aligned(16)));
static bool eeprom_cart_checked, eeprom_cart_valid;
static unsigned eeprom_probe_delay;
static bool eeprom_alternate;
static bool eeprom_backup_required;
static enum eeprom_capture_mode eeprom_capture_mode;

struct eeprom_swap_page {
    unsigned count;
    uint32_t words[ACCU_TRACE_PAGE_WORDS];
};
typedef struct eeprom_swap_page eeprom_swap_pages[EEPROM_SWAP_TRACE_PAGES];
#define eeprom_swap_traces (*(eeprom_swap_pages *)ACCU_SCRATCH(eeprom_swap_pages))
_Static_assert(sizeof(eeprom_swap_pages) <= ACCU_eeprom_swap_pages_BYTES, "EEPROM swap pages fit in scratch");

static void publish_eeprom_swap(unsigned first, unsigned paced, unsigned traces)
{
    struct accu_row page[1 + EEPROM_ADDED_ROWS + EEPROM_PROBE_ROWS];
    page[0] = rows[paced];
    memcpy(page + 1, rows + first, EEPROM_ADDED_ROWS * sizeof *page);
    unsigned count = 1 + EEPROM_ADDED_ROWS;
    for (unsigned id = EEPROM_BUSY_READ_ID; id <= EEPROM_BUSY_WRITE_ID; ++id) {
        const struct accu_row *probe = &rows[find_test(id)];
        if (probe->result.kind != ACCU_PENDING)
            page[count++] = *probe;
    }
    const unsigned result_pages = (count + ACCU_PAGE_SIZE - 1) / ACCU_PAGE_SIZE;
    begin_export(1, result_pages + eeprom_cart_checked + traces);
    for (unsigned i = 0; i < result_pages; ++i) {
        const unsigned remaining = count - i * ACCU_PAGE_SIZE;
        export_result_page(i, page + i * ACCU_PAGE_SIZE,
                           remaining < ACCU_PAGE_SIZE ? remaining : ACCU_PAGE_SIZE);
    }
    if (eeprom_cart_checked) {
        uint8_t *const packet = accu_export.packet[result_pages];
        memset(packet, 0, ACCU_PACKET_MAX);
        accu_cart_packet(packet, eeprom_cart_valid ? eeprom_cart_header : NULL,
                         result_pages, accu_export.pages, generation);
    }
    for (unsigned i = 0; i < traces; ++i) {
        const unsigned index = result_pages + eeprom_cart_checked + i;
        uint8_t *const packet = accu_export.packet[index];
        memset(packet, 0, ACCU_PACKET_MAX);
        accu_eeprom_packet(packet, eeprom_swap_traces[i].words, eeprom_swap_traces[i].count,
                           index, accu_export.pages, generation);
    }
    finish_export();
}

static void draw_eeprom_cart(surface_t *screen, const struct screen_style *style)
{
    char label[40] = "Unknown cartridge";
    if (eeprom_cart_valid) {
        char title[ACCU_CART_TITLE_BYTES + 1], code[ACCU_CART_CODE_BYTES + 1];
        cart_label(title, eeprom_cart_header + ACCU_CART_TITLE_OFFSET, ACCU_CART_TITLE_BYTES);
        cart_label(code, eeprom_cart_header + ACCU_CART_CODE_OFFSET, ACCU_CART_CODE_BYTES);
        snprintf(label, sizeof label, "%s  %s rev %u", title[0] ? title : "Untitled ROM",
                 code[0] ? code : "????", (unsigned)eeprom_cart_header[ACCU_CART_REVISION_OFFSET]);
    }
    draw_text(screen, style, 10, 38, style->value, label);
}

static void draw_eeprom_swap(surface_t *screen, unsigned first, unsigned paced, const char *status,
                             enum export_view view, unsigned page)
{
    static const char *const labels[] = {
        "Capacity (bytes)", "Read 8", "Quick write 8", "Read 512",
        "Write 8", "Write 16", "Write 32", "Write 512",
    };
    _Static_assert(sizeof labels / sizeof *labels == EEPROM_ADDED_ROWS, "EEPROM results layout");
    const struct screen_style style = screen_style();
    graphics_fill_screen(screen, style.background);
    if (view != EXPORT_TEXT) {
        draw_export(screen, &style, view, page, false, false);
        display_show(screen);
        return;
    }
    draw_text(screen, &style, 10, 10, style.label, "Accu64   EEPROM CARTRIDGE SWAP");
    draw_text(screen, &style, 10, 24, style.value, status);
    if (eeprom_cart_checked)
        draw_eeprom_cart(screen, &style);
    char settings[48];
    snprintf(settings, sizeof settings, "%u ms  R %s / W %s%s", eeprom_probe_delay,
             eeprom_alternate ? "other" : "same", eeprom_alternate ? "same" : "other",
             eeprom_capture_mode == EEPROM_CAPTURE_IDENTICAL ? "  Same data" :
             eeprom_capture_mode == EEPROM_CAPTURE_REVERSE ? "  Reverse" : "");
    draw_text(screen, &style, 10, 51, style.label, settings);
    for (unsigned i = 0; i < EEPROM_ADDED_ROWS; ++i) {
        const struct accu_result *const r = &rows[first + i].result;
        const int y = 64 + 11 * i;
        if (r->kind == ACCU_OBSERVED)
            draw_numeric_field(screen, &style, y, labels[i], "%" PRId64,
                               i ? r->value : r->value * 8);
        else
            draw_field(screen, &style, y, labels[i], r->kind == ACCU_PENDING ? "--" :
                       r->kind == ACCU_SKIPPED && r->value == ACCU_SKIP_NO_EEPROM ? "No EEPROM" :
                       accu_kind_name(r->kind));
    }
    const struct accu_result *const r = &rows[paced].result;
    if (r->kind == ACCU_OBSERVED)
        draw_numeric_field(screen, &style, 157, "Paced write", "%" PRId64, r->value);
    else
        draw_field(screen, &style, 157, "Paced write", r->kind == ACCU_PENDING ? "--" :
                   r->kind == ACCU_SKIPPED && r->value == 4 ? "No EEPROM" : accu_kind_name(r->kind));
    draw_button(screen, &style, 10, 169, "A", "Read + backup");
    draw_button(screen, &style, 180, 169, "L", "Read probe");
    draw_button(screen, &style, 10, 180, "B", "Read + writeback");
    draw_button(screen, &style, 180, 180, "R", "Write probe");
    draw_button(screen, &style, 10, 191, "Z", "Overwrite + restore");
    draw_button(screen, &style, 180, 191, "START", "Run all");
    draw_button(screen, &style, 10, 202, "C-up", "Trace 512 write");
    draw_button(screen, &style, 180, 202, "C-down", "Option");
    draw_button(screen, &style, 10, 213, "D-pad", "Probe setup");
    draw_button(screen, &style, 180, 213, "C-right", "Export");
    draw_text(screen, &style, 10, 225, style.label, "Times in CP0 Count. Power off to exit.");
    display_show(screen);
}

static void run_eeprom_swap_row(unsigned index, bool ready)
{
    accu_trace_work_begin();
    if (ready)
        accu_run_guarded(&rows[index]);
    else
        accu_skip(&rows[index].result, 0x100);
}

static unsigned append_eeprom_swap_trace(unsigned id, unsigned total)
{
    const unsigned count = accu_eeprom_trace_pages(id);
    for (unsigned j = 0; j < count; ++j) {
        assert(total < sizeof eeprom_swap_traces / sizeof *eeprom_swap_traces);
        eeprom_swap_traces[total].count =
            accu_eeprom_trace_words(id, j, eeprom_swap_traces[total].words);
        ++total;
    }
    return total;
}

static unsigned capture_eeprom_swap_row(unsigned index, bool ready, unsigned total)
{
    run_eeprom_swap_row(index, ready);
    return ready ? append_eeprom_swap_trace(rows[index].test->id, total) : total;
}

static unsigned run_eeprom_swap(unsigned first, unsigned fixture, joypad_buttons_t buttons)
{
    /* Joypad queues its async reads from the VI callback. Mask it while
     * SI is in use and leave the active framebuffer scanning out. */
    volatile uint32_t *const mi_mask = (void *)0xa430000c;
    const bool vi_enabled = (*mi_mask & 8u) != 0;
    *mi_mask = 0x40;
    dma_barrier();
    const bool ready = quiesce_joybus();
    const bool detail = buttons.c_up && !buttons.start && !buttons.b && !buttons.a;
    const bool simple = buttons.a || buttons.b || buttons.start;
    const bool backup = buttons.a && !buttons.start && !buttons.b;
    unsigned total = 0;
    bool failed = false;
    eeprom_backup_required = false;
    if (!backup && ready) {
        accu_eeprom_swap_config(false, true, false, eeprom_probe_delay, eeprom_alternate, eeprom_capture_mode);
        const unsigned index = find_test(EEPROM_FULL_READ_ID);
        run_eeprom_swap_row(index, true);
        const enum accu_kind kind = rows[index].result.kind;
        if (kind != ACCU_EQUAL) {
            eeprom_backup_required = kind != ACCU_SKIPPED;
            failed = true;
            total = append_eeprom_swap_trace(EEPROM_FULL_READ_ID, total);
        } else {
            rows[index].result = (struct accu_result){0};
        }
    }
    if (!failed)
        accu_eeprom_swap_config(backup, false, detail, eeprom_probe_delay, eeprom_alternate, eeprom_capture_mode);
    if (!failed && detail) {
        total = capture_eeprom_swap_row(find_test(EEPROM_WRITE_512_ID), ready, total);
    } else if (!failed && simple) {
        for (unsigned i = first; i < first + EEPROM_ADDED_ROWS; ++i) {
            const unsigned id = rows[i].test->id;
            if (buttons.start || buttons.b || id == EEPROM_IDENTITY_ID ||
                id == EEPROM_READ_TIMING_ID || id == EEPROM_FULL_READ_ID) {
                total = capture_eeprom_swap_row(i, ready, total);
                if (rows[i].result.kind == ACCU_FAULT || rows[i].result.kind == ACCU_DIFFERENT) {
                    failed = true;
                    break;
                }
            }
        }
    }
    if (!failed && !detail && (buttons.start || !simple)) {
        const unsigned ids[] = {EEPROM_TIMING_ID, EEPROM_BUSY_READ_ID, EEPROM_BUSY_WRITE_ID};
        const unsigned selected = buttons.z ? 0 : buttons.l ? 1 : 2;
        const unsigned begin = buttons.start ? 0 : selected;
        const unsigned end = buttons.start ? sizeof ids / sizeof *ids : selected + 1;
        for (unsigned i = begin; i < end; ++i) {
            const unsigned id = ids[i];
            const unsigned index = i == 0 ? fixture : find_test(id);
            total = capture_eeprom_swap_row(index, ready, total);
            if (i == 0 && rows[index].result.kind == ACCU_EQUAL)
                accu_observe(&rows[index].result, accu_eeprom_paced_count());
            if (ready && (rows[index].result.kind == ACCU_FAULT || rows[index].result.kind == ACCU_DIFFERENT))
                break;
        }
    }
    if (vi_enabled)
        *mi_mask = 0x80;
    dma_barrier();
    return total;
}

static int discard_cart_log(char *data, unsigned len)
{
    (void)data;
    return len;
}

static void draw_eeprom_swap_setup(bool prompt_reset)
{
    surface_t *screen = display_get();
    const struct screen_style style = screen_style();
    graphics_fill_screen(screen, style.background);
    draw_text(screen, &style, 10, 10, style.label, "Accu64   EEPROM CARTRIDGE SWAP");
    draw_text(screen, &style, 10, 38, style.value, "Keep the Accu64 cartridge inserted.");
    if (prompt_reset) {
        draw_text(screen, &style, 10, 56, style.label, "Press");
        draw_button(screen, &style, 58, 56, "RESET", "to prepare the swap.");
    } else {
        draw_text(screen, &style, 10, 56, style.label, "Joybus failed. Power off to exit.");
    }
    display_show(screen);
}

static void eeprom_swap_mode(void)
{
    const unsigned first = find_test(EEPROM_IDENTITY_ID);
    const unsigned fixture = find_test(EEPROM_TIMING_ID);
    if (!accu_overlay_pin(rows[first].test)) {
        accu_skip(&rows[first].result, ACCU_SKIP_OVERLAY);
        selected = first;
        detail = true;
        rotating = show_summary = false;
        results_view = EXPORT_TEXT;
        return;
    }

    /* Stay in the EEPROM group until power-off. Controller input, display and
     * the pinned SI overlay all run from RDRAM after this point. */
    usb_available = isviewer_available = false;
    stdio_t silent = {.stderr_write = discard_cart_log};
    hook_stdio_calls(&silent);
    set_CART_interrupt(0);
    draw_eeprom_swap_setup(true);
    accu_cart_swap_prepare();
    if (!quiesce_joybus()) {
        draw_eeprom_swap_setup(false);
        for (;;)
            wait_ms(12);
    }
    for (unsigned i = first; i < first + EEPROM_ADDED_ROWS; ++i)
        rows[i].result = (struct accu_result){0};
    rows[fixture].result = (struct accu_result){0};
    const unsigned busy_read = find_test(EEPROM_BUSY_READ_ID);
    const unsigned busy_write = find_test(EEPROM_BUSY_WRITE_ID);
    rows[busy_read].result = rows[busy_write].result = (struct accu_result){0};
    generation++;
    publish_eeprom_swap(first, fixture, 0);

    const char *status = "Ready for cartridge swap";
    bool redraw = true, shown = false;
    bool accept_button = true;
    bool export_held = false;
    bool navigation_held = false;
    bool option_held = false;
    unsigned page = 0;
    enum export_view view = EXPORT_TEXT;
    while (true) {
        joypad_poll();
        const joypad_buttons_t buttons = joypad_get_buttons(JOYPAD_PORT_1);
        const bool action = buttons.start || buttons.b || buttons.a || buttons.z || buttons.l ||
                            buttons.r || buttons.c_up;
        if (buttons.c_right && !export_held && shown) {
            view = (view + 1) % EXPORT_VIEW_COUNT;
            redraw = true;
        }
        export_held = buttons.c_right;
        const bool navigation = buttons.d_left || buttons.d_right || buttons.d_up || buttons.d_down;
        if (navigation && !navigation_held) {
            if (view == EXPORT_TEXT) {
                if (buttons.d_up || buttons.d_down)
                    eeprom_alternate = !eeprom_alternate;
                else
                    eeprom_probe_delay = (eeprom_probe_delay + (buttons.d_right ? 1 : 9)) % 10;
            } else if (buttons.d_left || buttons.d_right) {
                page = step_export(page, view, buttons.d_right);
            }
            redraw = true;
        }
        navigation_held = navigation;
        if (buttons.c_down && !option_held && view == EXPORT_TEXT) {
            eeprom_capture_mode = (eeprom_capture_mode + 1) % (EEPROM_CAPTURE_REVERSE + 1);
            redraw = true;
        }
        option_held = buttons.c_down;
        if (!action)
            accept_button = true;
        if (shown && action && accept_button) {
            accept_button = false;
            for (unsigned i = first; i < first + EEPROM_ADDED_ROWS; ++i)
                rows[i].result = (struct accu_result){0};
            rows[fixture].result = (struct accu_result){0};
            rows[busy_read].result = rows[busy_write].result = (struct accu_result){0};
            eeprom_cart_valid = accu_read_cart_header(eeprom_cart_header);
            eeprom_cart_checked = true;
            surface_t *screen = display_try_get();
            if (screen)
                draw_eeprom_swap(screen, first, fixture, "Running tests...", EXPORT_TEXT, 0);
            const unsigned traces = run_eeprom_swap(first, fixture, buttons);
            generation++;
            publish_eeprom_swap(first, fixture, traces);
            page = 0;
            status = eeprom_backup_required ? "Press A and export a backup first"
                     : !buttons.start && !buttons.b && !buttons.a && !buttons.z && buttons.l
                     ? "Busy READ results in Export"
                     : !buttons.start && !buttons.b && !buttons.a && !buttons.z && buttons.r
                     ? "Busy WRITE results in Export" : "Results from the last run";
            redraw = true;
        }
        if (redraw) {
            surface_t *screen = display_try_get();
            if (screen) {
                draw_eeprom_swap(screen, first, fixture, status, view, page);
                redraw = false;
                shown = true;
            }
        }
        wait_ms(12);
    }
}

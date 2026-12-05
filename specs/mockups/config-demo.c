/* Offline interactive CONFIG (SETTINGS / FRIENDS / BLOCKED) mockup for 48K Spectrum. GPL-2.0-only. */
#include "app.h"
#include "view.h"
#include "session_events.h"
#include "net.h"
#include "contacts.h"
#include "conversation.h"
#include "saved.h"
#include "history.h"
#include "ui.h"
#include "ui_internal.h"
#include "frame.h"
#include <intrinsic.h>
#include <string.h>

static const struct { const char *name; uint8_t state, favorite; } roster[] = {
    {"Felissa", 0, 0}, {"Ada", 1, 1},  {"Bruno", 2, 0}, {"Iris", 0, 0},
    {"Nico", 3, 0},    {"Vega", 2, 1}, {"Leo", 0, 0},   {"Mara", 1, 0},
    {"Pixel", 3, 0},   {"Nora", 0, 1}, {"Teo", 3, 0},   {"Luna", 1, 0},
    {"Sol", 0, 0},     {"Alex", 1, 0}, {"Noa", 2, 0},   {"Max", 0, 1}
};
static const char *const conversation[] = {
    "+ Hi there!", "> Hi! Loud and clear.", "+ Got your tape ready?",
    "> I found it in the blue box with", "i the handwritten label. Side A has the",
    "i game we used to play after school.",
    "+ I remember the bird on the stairs.", "o We spent all afternoon in the first room",
    "o and never found out what the key was", "o for.",
    "> Mine's rewound. Is yours?"
};
#define ITEMS(a) (sizeof(a) / sizeof((a)[0]))

static char saved_entries[2][SAVED_LIMIT][17];

/* Mockup SETTINGS state: exposed for Z80 verification in tools/test_config_demo.py. */
uint8_t settings_open, settings_cursor;
int8_t cur_tz = 1, saved_tz = 1;
uint8_t cur_theme = 0, saved_theme = 0;
uint8_t cur_startup = 0, saved_startup = 0;
uint8_t cur_filter = 0, saved_filter = 0;

static const char *const theme_names[] = {"SPCTNX", "TERMNL", "COMNDR", "ALTOX"};
static const char *const startup_names[] = {"ONLINE", "AWAY", "BUSY", "OFFLINE"};
static const char *const filter_names[] = {"ALL", "FAVS ONLY"};

static uint8_t settings_dirty(void)
{
    return cur_tz != saved_tz || cur_theme != saved_theme ||
           cur_startup != saved_startup || cur_filter != saved_filter;
}

static void paint_settings_header(void)
{
    static const char hdr[] = "SETTINGS    ";
    uint8_t i;
    g_ps64_y = 3;
    g_ps64_attr = v40_palettes[current_theme - 1].chat_bar;
    for (i = 0; i < 12; ++i) {
        g_ps64_col = 3 + i;
        print_str64_char((uint8_t)hdr[i]);
    }
}

static void clear_editor_box(void)
{
    uint8_t scan;
    for (scan = 0; scan < 8; ++scan) {
        uint8_t *r20 = (uint8_t *)(uintptr_t)(0x5082u + ((uint16_t)scan << 8));
        uint8_t *r21 = (uint8_t *)(uintptr_t)(0x50A1u + ((uint16_t)scan << 8));
        memset(r20, 0, 29);
        memset(r21, 0, 30);
    }
}

static void format_tz(char *out, int8_t tz)
{
    uint8_t abs_tz = tz < 0 ? (uint8_t)(-tz) : (uint8_t)tz;
    out[0] = 'U'; out[1] = 'T'; out[2] = 'C';
    out[3] = tz < 0 ? '-' : '+';
    out[4] = (char)('0' + abs_tz / 10u);
    out[5] = (char)('0' + abs_tz % 10u);
    out[6] = 0;
}

static void paint_label_attr(uint8_t row)
{
    memset((void *)(uintptr_t)(0x58A3u + (uint16_t)row * 32u),
           v40_palettes[current_theme - 1].ink[5], 4);
}

static void paint_all_labels(void)
{
    static const uint8_t label_rows[] = {0, 1, 2, 3, 7, 8};
    uint8_t i;
    for (i = 0; i < 6; ++i) paint_label_attr(label_rows[i]);
}

static void draw_settings_row(uint8_t row, uint8_t focused, const char *label, const char *value)
{
    char buf[44];
    uint8_t pos = 0, i = 0;
    if (focused) {
        buf[pos++] = 'o'; buf[pos++] = ' '; buf[pos++] = '>'; buf[pos++] = ' ';
    } else {
        buf[pos++] = ' '; buf[pos++] = ' '; buf[pos++] = ' '; buf[pos++] = ' '; buf[pos++] = ' ';
    }
    while (label[i] && pos < 41) buf[pos++] = label[i++];
    if (value) {
        while (pos < (focused ? 16u : 17u)) buf[pos++] = ' ';
        i = 0;
        while (value[i] && pos < 43) buf[pos++] = value[i++];
    }
    buf[pos] = 0;
    ui_chat_row(row, buf);
    if (value) paint_label_attr(row);
}

static void paint_save_attr(void)
{
    memset((void *)0x5941u, v40_palettes[current_theme - 1].ink[4], 21);
}

static void draw_settings_item(uint8_t item)
{
    char tz_buf[7];
    uint8_t f = settings_cursor == item;
    if (item == 0) { format_tz(tz_buf, cur_tz); draw_settings_row(0, f, "TIMEZONE", tz_buf); }
    else if (item == 1) draw_settings_row(1, f, "THEME", theme_names[cur_theme]);
    else if (item == 2) draw_settings_row(2, f, "STARTUP", startup_names[cur_startup]);
    else if (item == 3) draw_settings_row(3, f, "FILTER", filter_names[cur_filter]);
    else if (item == 4) {
        if (settings_dirty()) {
            draw_settings_row(5, f, "SAVE", 0);
            paint_save_attr();
        } else {
            ui_chat_row(5, "");
        }
    }
}

static uint8_t settings_notice_ticks;
static const char *last_settings_notice;

static const char *settings_footer_hint(void)
{
    return settings_dirty()
        ? "      UNSAVED CHANGES. SAVE OR BREAK"
        : "           SETTINGS. EDIT OPENS MENU";
}

static void settings_notify(const char *msg)
{
    if (msg == last_settings_notice && settings_notice_ticks) return;
    last_settings_notice = msg;
    settings_notice_ticks = 250;
    ui_notify_now(msg);
}

static void draw_settings_all(void)
{
    uint8_t i;
    uint8_t hint_attr = v40_palettes[current_theme - 1].ink[7];
    for (i = 0; i < 4; ++i) draw_settings_item(i);
    ui_chat_row(4, "");
    draw_settings_item(4);
    ui_chat_row(6, "");
    draw_settings_row(7, 0, "SERVICE", "OUIJAZX.V1");
    draw_settings_row(8, 0, "NAME", "IGNACIO (CARTRIDGE)");
    ui_chat_row(9, "");
    ui_chat_row(10, "");
    ui_chat_row(11, "");
    ikkle_draw(15, 6, "CS+6/7 MOVE   ENTER/5/8 CHANGE", hint_attr);
    ikkle_draw(16, 6, "TAB: FRIENDS   BREAK: RETURN TO CHAT", hint_attr);
}

static void apply_tz(const AppView *app, int8_t old_tz, int8_t new_tz)
{
    int16_t h = (int16_t)app->clock_hour + (int16_t)new_tz - (int16_t)old_tz;
    while (h < 0) h += 24;
    while (h >= 24) h -= 24;
    app_time((uint8_t)h, app->clock_minute, app->clock_second);
    if (settings_open) paint_settings_header();
}

static void apply_filter(uint8_t target)
{
    if (contacts_filtered() != target) {
        contacts_toggle_favorites();
        ui_render(UI_LOBBY);
    }
}

static void apply_live_preview(const AppView *app, int8_t old_tz)
{
    if (cur_tz != old_tz) apply_tz(app, old_tz, cur_tz);
    if (current_theme != (uint8_t)(cur_theme + 1u)) ui_key((uint8_t)('1' + cur_theme));
    apply_filter(cur_filter);
}

static void revert_settings(const AppView *app)
{
    int8_t old_tz = cur_tz;
    cur_tz = saved_tz;
    cur_theme = saved_theme;
    cur_startup = saved_startup;
    cur_filter = saved_filter;
    apply_live_preview(app, old_tz);
}

static void open_settings(void)
{
    settings_open = 1;
    settings_cursor = 0;
    last_settings_notice = 0;
    settings_notice_ticks = 0;
    clear_editor_box();
    paint_settings_header();
    draw_settings_all();
    settings_notify(settings_footer_hint());
}

static void close_settings_to_chat(const AppView *app)
{
    uint8_t discarded = settings_dirty();
    if (discarded) revert_settings(app);
    settings_open = 0;
    settings_notice_ticks = 0;
    last_settings_notice = 0;
    ui_render(UI_ALL);
    ui_notify_now(discarded ? "Unsaved changes discarded" : "         ENTER sends. BREAK contacts");
}

static void step_setting(const AppView *app, uint8_t item, int8_t dir)
{
    if (item == 0) {
        int8_t old_tz = cur_tz;
        cur_tz += dir;
        if (cur_tz > 14) cur_tz = -12;
        else if (cur_tz < -12) cur_tz = 14;
        apply_tz(app, old_tz, cur_tz);
    } else if (item == 1) {
        cur_theme = (uint8_t)((cur_theme + 4 + dir) & 3);
        ui_key((uint8_t)('1' + cur_theme));
        paint_all_labels();
    } else if (item == 2) {
        cur_startup = (uint8_t)((cur_startup + 4 + dir) & 3);
    } else if (item == 3) {
        cur_filter ^= 1u;
        apply_filter(cur_filter);
    }
    draw_settings_item(item);
    draw_settings_item(4);
    settings_notify(settings_footer_hint());
}

static void handle_settings_key(const AppView *app, uint8_t key)
{
    if (key == 3 || key == 27) {
        close_settings_to_chat(app);
        return;
    }
    if (key == 6) {
        settings_open = 0;
        settings_notice_ticks = 0;
        last_settings_notice = 0;
        app_action(UI_ACTION_CONFIG);
        ui_render(UI_ALL);
        ui_notify_now("      CS+6/7 select. EDIT opens menu");
        return;
    }
    if (key == 7) {
        close_settings_to_chat(app);
        app_key(7);
        return;
    }
    if (key == 10) {
        uint8_t max_item = settings_dirty() ? 4u : 3u;
        if (settings_cursor < max_item) {
            uint8_t old = settings_cursor++;
            draw_settings_item(old);
            draw_settings_item(settings_cursor);
        }
        return;
    }
    if (key == 11) {
        if (settings_cursor > 0) {
            uint8_t old = settings_cursor--;
            draw_settings_item(old);
            draw_settings_item(settings_cursor);
        }
        return;
    }
    if (key == 8 || key == 9) {
        if (settings_cursor < 4) step_setting(app, settings_cursor, key == 9 ? 1 : -1);
        return;
    }
    if (key == 13 || key == 32) {
        if (settings_cursor < 4) {
            step_setting(app, settings_cursor, 1);
        } else if (settings_cursor == 4) {
            saved_tz = cur_tz;
            saved_theme = cur_theme;
            saved_startup = cur_startup;
            saved_filter = cur_filter;
            settings_cursor = 0;
            draw_settings_item(4);
            draw_settings_item(0);
            settings_notify("Settings saved");
        }
    }
}

void main(void)
{
    uint8_t i, key, changed;
    char serial[17];
    const char *draft = "Brilliant! I've got the same tape here. Shall we load it together?";
    const AppView *app = view_app();
    static char filler[TEXT_MAX + 1];
    intrinsic_di();
    app_init();
    strcpy(serial, "0000000000000000");
    for (i = 0; i < ITEMS(roster); ++i) {
        serial[15] = '0' + (i >= 10 ? i + 39 : i);
        contacts_peer(serial, roster[i].name, roster[i].state != 3, &changed);
        if (roster[i].state != 3) contacts_state(i, roster[i].state, 1);
        contacts_favorite(i, roster[i].favorite);
        if (i == 8) {
            contacts_block(i, 1);
            saved_set_blocked(serial, 1);
        } else {
            contacts_answer(i, 1);
            if (roster[i].favorite) saved_set_favorite(serial, 1);
        }
    }
    contacts_set_linked(0, 1);
    app_ready("Ignacio");
    memset(filler, 'x', TEXT_MAX); filler[TEXT_MAX] = 0;
    conversation_open(0);
    conversation_receive(0, 1, filler); conversation_receive(0, 2, filler);
    filler[72] = 0; conversation_receive(0, 3, filler);
    while (app->selected != 0) app_key(10);
    app_key(13);
    while (*draft) conversation_edit(0, (uint8_t)*draft++);
    app_time(14, 23, 9);
    ui_render(UI_ALL);
    open_settings();
    for (;;) {
        frame_wait();
        app_tick();
        ui_tick();
        if (settings_open && settings_notice_ticks && !--settings_notice_ticks) {
            last_settings_notice = 0;
            settings_notify(settings_footer_hint());
        }
        key = read_key();
        if (!key) continue;
        if (settings_open) {
            handle_settings_key(app, key);
            continue;
        }
        if (app->saved_list == 2 && key == 6) {
            app_key(27);
            open_settings();
            continue;
        }
        if (app->saved_list && (key == 3 || key == 27 || key == 7)) {
            uint8_t discarded = settings_dirty();
            if (discarded) revert_settings(app);
            app_key(key);
            if (discarded) ui_notify_now("Unsaved changes discarded");
            continue;
        }
        {
            uint8_t was_menu = ui_menu_shown();
            uint8_t was_saved = app->saved_list;
            if (key == 7 || ui_menu_shown() || app->saved_list || key == 10 || key == 11 ||
                key == 3 || key == 27 || (key == 13 && app->selected != app->open)) {
                app_key(key);
                if (was_menu && !was_saved && app->saved_list == 1) {
                    app_key(27);
                    open_settings();
                }
            } else if ((key | 32) == 'f') {
                app_action(UI_ACTION_FILTER);
            }
        }
    }
}

static uint8_t find_saved(uint8_t list, const char *id)
{
    uint8_t i;
    for (i = 0; i < SAVED_LIMIT; ++i)
        if (saved_entries[list][i][0] && !strcmp(saved_entries[list][i], id)) return i;
    return SAVED_LIMIT;
}

static uint8_t set_saved(uint8_t list, const char *id, uint8_t on)
{
    uint8_t i = find_saved(list, id);
    if (on) {
        if (i < SAVED_LIMIT) return 1;
        for (i = 0; i < SAVED_LIMIT; ++i)
            if (!saved_entries[list][i][0]) {
                strncpy(saved_entries[list][i], id, 16);
                saved_entries[list][i][16] = 0;
                return 1;
            }
        return 0;
    }
    if (i < SAVED_LIMIT) saved_entries[list][i][0] = 0;
    return 1;
}

const char *history_read(uint16_t key) __z88dk_fastcall
{
    return key < ITEMS(conversation) ? conversation[key] : "";
}
uint8_t saved_load_all(void) { return 1; }
uint8_t history_init(void) { return 1; }
void history_expect_older(void) {}
uint8_t history_write(uint16_t key, const char *text) __z88dk_callee
{ (void)key; (void)text; return 1; }

char *net_identify(void) { return 0; }
void net_connect(void) {}
void net_close(void) {}
void net_poll(void) {}
void net_cancel_send(void) {}
void net_forget(uint8_t slot) __z88dk_fastcall { (void)slot; }
void net_block(uint8_t slot) __z88dk_fastcall { (void)slot; }
void net_reject(uint8_t slot) __z88dk_fastcall { (void)slot; }
uint8_t net_request(uint8_t slot) __z88dk_fastcall { (void)slot; return 0; }
uint8_t net_hold(uint8_t slot) __z88dk_fastcall { (void)slot; return 0; }
uint8_t net_set_state(uint8_t state) __z88dk_fastcall { (void)state; return 1; }
uint8_t saved_is_favorite(const char *id) __z88dk_fastcall { return find_saved(0, id) < SAVED_LIMIT; }
uint8_t saved_is_blocked(const char *id) __z88dk_fastcall { return find_saved(1, id) < SAVED_LIMIT; }
uint8_t saved_set_favorite(const char *id, uint8_t on) __z88dk_callee { return set_saved(0, id, on); }
uint8_t saved_set_blocked(const char *id, uint8_t on) __z88dk_callee { return set_saved(1, id, on); }
uint8_t saved_ready(uint8_t list) __z88dk_fastcall { return list < 2; }
const char *saved_entry(uint8_t list, uint8_t index) __z88dk_callee
{
    return list < 2 && index < SAVED_LIMIT && saved_entries[list][index][0] ? saved_entries[list][index] : 0;
}
uint8_t saved_remove(uint8_t list, uint8_t index) __z88dk_callee
{
    if (list >= 2 || index >= SAVED_LIMIT || !saved_entries[list][index][0]) return 0;
    saved_entries[list][index][0] = 0;
    return 1;
}
uint8_t net_send_message(uint8_t slot, uint16_t id, const char *text) __z88dk_callee
{ (void)slot; (void)id; (void)text; return 0; }

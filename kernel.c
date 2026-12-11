#include <stdint.h>
#include <stddef.h>
#include "font8x8.h"

/* VGA Mode 13h */
#define GFX_W 320
#define GFX_H 200
#define FB ((volatile uint8_t *)0xA0000)

#define COL_BLACK  0
#define COL_DESK   1
#define COL_BAR    2
#define COL_TITLE  3
#define COL_BODY   4
#define COL_TEXT   5
#define COL_ACCENT 6
#define COL_SHADOW 7
#define COL_LIGHT  8
#define COL_CURSOR 9
#define COL_DOT    10
#define COL_BTN    11
#define COL_BTNON  12
#define COL_ICON   13
#define COL_WARN   14
#define COL_OK     15

#define WIN_X 8
#define WIN_Y 18
#define WIN_W 304
#define WIN_H 160
#define TITLE_H 12
#define MENUBAR_H 10
#define BODY_X (WIN_X + 2)
#define BODY_Y (WIN_Y + TITLE_H + MENUBAR_H + 2)
#define BODY_W (WIN_W - 4)
#define BODY_H (WIN_H - TITLE_H - MENUBAR_H - 14)
#define TASK_Y 184
#define TASK_H 16

#define FONT_W 8
#define FONT_H 8
#define TEXT_COLS (BODY_W / FONT_W)
#define TEXT_ROWS (BODY_H / FONT_H)

#define NOTES_CAP  4096
#define TERM_HIST  128
#define TERM_VIEW  (TEXT_ROWS - 1)
#define TERM_COLS  TEXT_COLS
#define CMD_CAP    72
#define KEY_QUEUE  32

enum {
    APP_DESK = 0,
    APP_NOTES,
    APP_TERM,
    APP_FILES,
    APP_CALC,
    APP_SETT,
    APP_COUNT
};

#define K_LEFT  ((char)0x11)
#define K_RIGHT ((char)0x12)
#define K_UP    ((char)0x13)
#define K_DOWN  ((char)0x14)
#define K_HOME  ((char)0x15)
#define K_END   ((char)0x16)
#define K_PGUP  ((char)0x17)
#define K_PGDN  ((char)0x18)
#define K_F1    ((char)0x81)
#define K_F2    ((char)0x82)
#define K_F3    ((char)0x83)
#define K_F4    ((char)0x84)
#define K_F5    ((char)0x85)
#define K_CAPS  ((char)0x90)

/* ---------- Port I/O ---------- */
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}
static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

/* ---------- libc ---------- */
static size_t kstrlen(const char *s) {
    size_t n = 0;
    while (s[n]) n++;
    return n;
}
static int kstrcmp(const char *a, const char *b) {
    while (*a && *a == *b) { a++; b++; }
    return (unsigned char)*a - (unsigned char)*b;
}
static int kstrncmp(const char *a, const char *b, size_t n) {
    for (size_t i = 0; i < n; i++) {
        unsigned char ca = (unsigned char)a[i], cb = (unsigned char)b[i];
        if (ca != cb || !ca || !cb) return ca - cb;
    }
    return 0;
}
static void kmemcpy(void *dst, const void *src, size_t n) {
    uint8_t *d = dst;
    const uint8_t *s = src;
    for (size_t i = 0; i < n; i++) d[i] = s[i];
}
static void u32_to_dec(uint32_t v, char *out, size_t cap) {
    char tmp[16];
    int n = 0;
    if (!cap) return;
    if (!v) tmp[n++] = '0';
    else while (v && n < 15) { tmp[n++] = (char)('0' + v % 10); v /= 10; }
    size_t o = 0;
    while (n > 0 && o + 1 < cap) out[o++] = tmp[--n];
    out[o] = 0;
}
static void u32_to_dec_pad(uint32_t v, char *out, int width) {
    char tmp[16];
    u32_to_dec(v, tmp, sizeof(tmp));
    int n = (int)kstrlen(tmp);
    int i = 0;
    while (i < width - n) out[i++] = '0';
    for (int j = 0; j < n; j++) out[i++] = tmp[j];
    out[i] = 0;
}
static int clampi(int v, int lo, int hi) {
    if (v < lo) return lo;
    if (v > hi) return hi;
    return v;
}

/* ---------- System state ---------- */
static uint32_t uptime_ticks;
static int theme_id; /* 0 teal, 1 night, 2 sand, 3 grape */
static int start_open;
static int caps_on;
static int power_off; /* shutdown screen */

/* ---------- Graphics ---------- */
static void dac_set(uint8_t idx, uint8_t r, uint8_t g, uint8_t b) {
    outb(0x3C8, idx);
    outb(0x3C9, (uint8_t)(r >> 2));
    outb(0x3C9, (uint8_t)(g >> 2));
    outb(0x3C9, (uint8_t)(b >> 2));
}

static void apply_theme(void) {
    /* Shared chrome */
    dac_set(COL_BLACK,  0, 0, 0);
    dac_set(COL_BAR,    200, 200, 205);
    dac_set(COL_TITLE,  40, 80, 180);
    dac_set(COL_BODY,   235, 235, 240);
    dac_set(COL_TEXT,   20, 20, 30);
    dac_set(COL_ACCENT, 250, 250, 255);
    dac_set(COL_SHADOW, 60, 60, 70);
    dac_set(COL_LIGHT,  255, 255, 255);
    dac_set(COL_CURSOR, 255, 80, 40);
    dac_set(COL_BTN,    180, 180, 190);
    dac_set(COL_BTNON,  50, 100, 200);
    dac_set(COL_ICON,   250, 210, 80);
    dac_set(COL_WARN,   220, 80, 60);
    dac_set(COL_OK,     40, 160, 90);
    if (theme_id == 1) {
        dac_set(COL_DESK, 20, 28, 48);
        dac_set(COL_DOT,  40, 55, 80);
        dac_set(COL_TITLE, 70, 50, 140);
    } else if (theme_id == 2) {
        dac_set(COL_DESK, 180, 150, 100);
        dac_set(COL_DOT,  140, 110, 70);
        dac_set(COL_TITLE, 120, 70, 40);
    } else if (theme_id == 3) {
        dac_set(COL_DESK, 90, 50, 110);
        dac_set(COL_DOT,  60, 30, 80);
        dac_set(COL_TITLE, 130, 40, 100);
    } else {
        dac_set(COL_DESK, 32, 120, 140);
        dac_set(COL_DOT,  20, 90, 110);
        dac_set(COL_TITLE, 40, 80, 180);
    }
}

static void gfx_init(void) { theme_id = 0; apply_theme(); }

static void put_pixel(int x, int y, uint8_t c) {
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) return;
    FB[y * GFX_W + x] = c;
}
static uint8_t get_pixel(int x, int y) {
    if ((unsigned)x >= GFX_W || (unsigned)y >= GFX_H) return 0;
    return FB[y * GFX_W + x];
}
static void fill_rect(int x, int y, int w, int h, uint8_t c) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            put_pixel(x + i, y + j, c);
}
static void hline(int x, int y, int w, uint8_t c) {
    for (int i = 0; i < w; i++) put_pixel(x + i, y, c);
}
static void vline(int x, int y, int h, uint8_t c) {
    for (int j = 0; j < h; j++) put_pixel(x, y + j, c);
}
static void draw_char(int x, int y, char ch, uint8_t fg, uint8_t bg) {
    unsigned char u = (unsigned char)ch;
    const unsigned char *glyph =
        (u < 32 || u > 127) ? font8x8_basic[0] : font8x8_basic[u - 32];
    for (int row = 0; row < 8; row++) {
        unsigned char bits = glyph[row];
        for (int col = 0; col < 8; col++)
            put_pixel(x + col, y + row, (bits & (1u << col)) ? fg : bg);
    }
}
static void draw_text(int x, int y, const char *s, uint8_t fg, uint8_t bg) {
    for (int i = 0; s[i]; i++)
        draw_char(x + i * FONT_W, y, s[i], fg, bg);
}
static void draw_bevel(int x, int y, int w, int h, int raised) {
    uint8_t a = raised ? COL_LIGHT : COL_SHADOW;
    uint8_t b = raised ? COL_SHADOW : COL_LIGHT;
    hline(x, y, w, a); vline(x, y, h, a);
    hline(x, y + h - 1, w, b); vline(x + w - 1, y, h, b);
}

static void soft_reboot(void) {
    for (int i = 0; i < 100000; i++) if ((inb(0x64) & 2) == 0) break;
    outb(0x64, 0xFE);
    for (;;) __asm__ volatile ("hlt");
}

static void do_shutdown(void) {
    power_off = 1;
    fill_rect(0, 0, GFX_W, GFX_H, COL_BLACK);
    draw_text(88, 88, "It is now safe", COL_LIGHT, COL_BLACK);
    draw_text(72, 104, "to turn off MyOS.", COL_LIGHT, COL_BLACK);
    draw_text(96, 130, "Enter=reboot", COL_BTN, COL_BLACK);
}

/* ---------- Clock ---------- */
static void format_clock(char *out) {
    /* ~55 ticks ~ 1 fake second depending on busy loop */
    uint32_t secs = uptime_ticks / 40;
    uint32_t mins = (secs / 60) % 60;
    uint32_t hrs = (9 + secs / 3600) % 24; /* boot ~09:00 */
    char h[4], m[4];
    u32_to_dec_pad(hrs, h, 2);
    u32_to_dec_pad(mins, m, 2);
    out[0] = h[0]; out[1] = h[1]; out[2] = ':';
    out[3] = m[0]; out[4] = m[1]; out[5] = 0;
}

/* ---------- Desktop icons ---------- */
typedef struct {
    int x, y;
    const char *label;
    int app;
} DeskIcon;

static const DeskIcon desk_icons[] = {
    {16, 24, "Notes", APP_NOTES},
    {16, 64, "Term", APP_TERM},
    {16, 104, "Files", APP_FILES},
    {72, 24, "Calc", APP_CALC},
    {72, 64, "Setup", APP_SETT},
};
#define DESK_ICON_N (sizeof(desk_icons) / sizeof(desk_icons[0]))

static void draw_icon(int x, int y, const char *label) {
    fill_rect(x, y, 28, 22, COL_ICON);
    draw_bevel(x, y, 28, 22, 1);
    fill_rect(x + 6, y + 5, 16, 10, COL_TITLE);
    draw_text(x - 2, y + 24, label, COL_LIGHT, COL_DESK);
}

static void draw_menubar(void) {
    fill_rect(WIN_X + 1, WIN_Y + TITLE_H + 1, WIN_W - 2, MENUBAR_H, COL_BAR);
    draw_text(WIN_X + 4, WIN_Y + TITLE_H + 2, "F1-F5 apps   Esc back/clear", COL_TEXT, COL_BAR);
}

static void draw_window(const char *title) {
    fill_rect(WIN_X + 3, WIN_Y + 3, WIN_W, WIN_H, COL_SHADOW);
    fill_rect(WIN_X, WIN_Y, WIN_W, WIN_H, COL_BODY);
    draw_bevel(WIN_X, WIN_Y, WIN_W, WIN_H, 1);
    fill_rect(WIN_X + 1, WIN_Y + 1, WIN_W - 2, TITLE_H, COL_TITLE);
    draw_text(WIN_X + 4, WIN_Y + 2, title, COL_ACCENT, COL_TITLE);
    /* Close box */
    fill_rect(WIN_X + WIN_W - 14, WIN_Y + 2, 10, 9, COL_WARN);
    draw_text(WIN_X + WIN_W - 13, WIN_Y + 2, "X", COL_ACCENT, COL_WARN);
    draw_menubar();
}

static void draw_desktop(void) {
    fill_rect(0, 0, GFX_W, GFX_H, COL_DESK);
    for (int y = 16; y < TASK_Y; y += 10)
        for (int x = 4; x < GFX_W; x += 14)
            put_pixel(x, y, COL_DOT);

    fill_rect(0, 0, GFX_W, 14, COL_BAR);
    hline(0, 14, GFX_W, COL_SHADOW);
    draw_text(4, 3, "MyOS 0.2", COL_TEXT, COL_BAR);
    draw_text(80, 3, "Aim orange cursor, or F1-F5", COL_TEXT, COL_BAR);
    if (caps_on) draw_text(260, 3, "CAPS", COL_WARN, COL_BAR);

    for (size_t i = 0; i < DESK_ICON_N; i++)
        draw_icon(desk_icons[i].x, desk_icons[i].y, desk_icons[i].label);
}

static void draw_start_menu(void) {
    int mx = 4, my = TASK_Y - 92, mw = 100, mh = 90;
    fill_rect(mx + 2, my + 2, mw, mh, COL_SHADOW);
    fill_rect(mx, my, mw, mh, COL_BODY);
    draw_bevel(mx, my, mw, mh, 1);
    fill_rect(mx + 1, my + 1, 14, mh - 2, COL_TITLE);
    draw_text(mx + 18, my + 4,  "Notes", COL_TEXT, COL_BODY);
    draw_text(mx + 18, my + 16, "Terminal", COL_TEXT, COL_BODY);
    draw_text(mx + 18, my + 28, "Files", COL_TEXT, COL_BODY);
    draw_text(mx + 18, my + 40, "Calculator", COL_TEXT, COL_BODY);
    draw_text(mx + 18, my + 52, "Settings", COL_TEXT, COL_BODY);
    hline(mx + 16, my + 64, mw - 20, COL_SHADOW);
    draw_text(mx + 18, my + 68, "Reboot", COL_TEXT, COL_BODY);
    draw_text(mx + 18, my + 80, "Shut Down", COL_WARN, COL_BODY);
}

static void draw_taskbar(int app) {
    fill_rect(0, TASK_Y, GFX_W, TASK_H, COL_BAR);
    hline(0, TASK_Y, GFX_W, COL_LIGHT);

    uint8_t sbg = start_open ? COL_BTNON : COL_OK;
    fill_rect(2, TASK_Y + 2, 44, 12, sbg);
    draw_bevel(2, TASK_Y + 2, 44, 12, !start_open);
    draw_text(6, TASK_Y + 4, "Start", COL_ACCENT, sbg);

    struct { int app; const char *lab; int x; int w; } tabs[] = {
        {APP_NOTES, "Notes", 50, 44},
        {APP_TERM,  "Term",  96, 40},
        {APP_FILES, "Files", 138, 44},
        {APP_CALC,  "Calc",  184, 40},
        {APP_SETT,  "Setup", 226, 44},
    };
    for (int i = 0; i < 5; i++) {
        uint8_t bg = app == tabs[i].app ? COL_BTNON : COL_BTN;
        uint8_t fg = app == tabs[i].app ? COL_ACCENT : COL_TEXT;
        fill_rect(tabs[i].x, TASK_Y + 2, tabs[i].w, 12, bg);
        draw_text(tabs[i].x + 4, TASK_Y + 4, tabs[i].lab, fg, bg);
    }

    char clk[8];
    format_clock(clk);
    fill_rect(274, TASK_Y + 2, 42, 12, COL_BTN);
    draw_bevel(274, TASK_Y + 2, 42, 12, 0);
    draw_text(278, TASK_Y + 4, clk, COL_TEXT, COL_BTN);
}

/* ---------- KBC / mouse / keyboard ---------- */
static void kbc_wait_write(void) {
    for (int i = 0; i < 100000; i++) if ((inb(0x64) & 2) == 0) return;
}
static void kbc_flush(void) {
    for (int i = 0; i < 256; i++) {
        if ((inb(0x64) & 1) == 0) break;
        (void)inb(0x60);
    }
}
static void mouse_write(uint8_t val) {
    kbc_wait_write(); outb(0x64, 0xD4);
    kbc_wait_write(); outb(0x60, val);
}
static int mouse_try_read(uint8_t *out) {
    for (int i = 0; i < 100000; i++) {
        if (inb(0x64) & 1) { *out = inb(0x60); return 1; }
    }
    return 0;
}
static int mouse_cmd(uint8_t cmd) {
    uint8_t ack = 0;
    mouse_write(cmd);
    return mouse_try_read(&ack) && ack == 0xFA;
}
static int mouse_set_sample(uint8_t rate) {
    uint8_t ack = 0;
    if (!mouse_cmd(0xF3)) return 0;
    mouse_write(rate);
    return mouse_try_read(&ack) && ack == 0xFA;
}

static int mouse_x = 310, mouse_y = 5;
static int mouse_acc_x, mouse_acc_y;
static int mouse_buttons, mouse_prev_buttons;
static int mouse_packet_idx, mouse_packet_size = 3;
static uint8_t mouse_packet[4];
static int mouse_moved, mouse_clicked, mouse_wheel;
static int mouse_btn_armed; /* press seen; click fires on release */
static uint8_t mouse_saved[48];
static int mouse_cursor_on, mouse_draw_x, mouse_draw_y;

/* Guest pixels per mickey (QEMU relative mouse is sluggish at 1:1). */
#define MOUSE_SPEED 3

static void mouse_init(void) {
    kbc_flush();
    kbc_wait_write(); outb(0x64, 0xA8);
    kbc_wait_write(); outb(0x64, 0x20);
    uint8_t status = 0x47, tmp = 0;
    if (mouse_try_read(&tmp)) status = tmp;
    status |= 0x02; status &= (uint8_t)~0x20;
    kbc_wait_write(); outb(0x64, 0x60);
    kbc_wait_write(); outb(0x60, status);
    (void)mouse_cmd(0xF6);
    mouse_packet_size = 3;
    if (mouse_set_sample(200) && mouse_set_sample(100) && mouse_set_sample(80)) {
        uint8_t ack = 0, id = 0;
        mouse_write(0xF2);
        if (mouse_try_read(&ack) && mouse_try_read(&id) && (id == 3 || id == 4))
            mouse_packet_size = 4;
    }
    (void)mouse_cmd(0xF4);
    mouse_packet_idx = 0;
    mouse_buttons = mouse_prev_buttons = 0;
    mouse_acc_x = mouse_acc_y = mouse_wheel = 0;
    kbc_flush();
}

static void mouse_handle_byte(uint8_t b) {
    if (mouse_packet_idx == 0 && (b & 0x08) == 0) return;
    mouse_packet[mouse_packet_idx++] = b;
    if (mouse_packet_idx < mouse_packet_size) return;
    mouse_packet_idx = 0;
    uint8_t flags = mouse_packet[0];
    if (flags & 0xC0) return;
    int dx = (int)mouse_packet[1];
    int dy = (int)mouse_packet[2];
    if (flags & 0x10) dx -= 256;
    if (flags & 0x20) dy -= 256;
    mouse_prev_buttons = mouse_buttons;
    mouse_buttons = flags & 7;
    /* Arm on press, fire on release — more reliable than edge-only press. */
    if (!(mouse_prev_buttons & 1) && (mouse_buttons & 1)) mouse_btn_armed = 1;
    if ((mouse_prev_buttons & 1) && !(mouse_buttons & 1) && mouse_btn_armed) {
        mouse_clicked = 1;
        mouse_btn_armed = 0;
    }
    if (mouse_packet_size >= 4) {
        int8_t z = (int8_t)mouse_packet[3];
        if (z) mouse_wheel += (z > 0) ? 1 : -1;
    }
    mouse_acc_x += dx * MOUSE_SPEED;
    mouse_acc_y -= dy * MOUSE_SPEED;
    while (mouse_acc_x >= 1) { mouse_x++; mouse_acc_x--; mouse_moved = 1; }
    while (mouse_acc_x <= -1) { mouse_x--; mouse_acc_x++; mouse_moved = 1; }
    while (mouse_acc_y >= 1) { mouse_y++; mouse_acc_y--; mouse_moved = 1; }
    while (mouse_acc_y <= -1) { mouse_y--; mouse_acc_y++; mouse_moved = 1; }
    mouse_x = clampi(mouse_x, 0, GFX_W - 1);
    mouse_y = clampi(mouse_y, 0, GFX_H - 1);
}

static const uint8_t cursor_mask[11] = {
    0x80,0xC0,0xE0,0xF0,0xF8,0xFC,0xF8,0xD8,0x8C,0x04,0x06
};
static void mouse_cursor_erase(void) {
    if (!mouse_cursor_on) return;
    int i = 0;
    for (int row = 0; row < 11; row++)
        for (int col = 0; col < 8; col++)
            if (cursor_mask[row] & (0x80 >> col))
                put_pixel(mouse_draw_x + col, mouse_draw_y + row, mouse_saved[i++]);
    mouse_cursor_on = 0;
}
static void mouse_cursor_draw(void) {
    mouse_cursor_erase();
    mouse_draw_x = mouse_x;
    mouse_draw_y = mouse_y;
    int i = 0;
    for (int row = 0; row < 11; row++)
        for (int col = 0; col < 8; col++)
            if (cursor_mask[row] & (0x80 >> col)) {
                mouse_saved[i++] = get_pixel(mouse_draw_x + col, mouse_draw_y + row);
                put_pixel(mouse_draw_x + col, mouse_draw_y + row, COL_CURSOR);
            }
    mouse_cursor_on = 1;
}

/* Update clock without tearing the whole desktop (avoids blink/lag). */
static void refresh_clock(void) {
    char clk[8];
    format_clock(clk);
    mouse_cursor_erase();
    fill_rect(274, TASK_Y + 2, 42, 12, COL_BTN);
    draw_bevel(274, TASK_Y + 2, 42, 12, 0);
    draw_text(278, TASK_Y + 4, clk, COL_TEXT, COL_BTN);
    mouse_cursor_draw();
}

/* ---------- Keyboard ---------- */
static const char keymap[58] = {
    0,27,'1','2','3','4','5','6','7','8','9','0','-','=','\b',
    '\t','q','w','e','r','t','y','u','i','o','p','[',']','\n',
    0,'a','s','d','f','g','h','j','k','l',';','\'','`',
    0,'\\','z','x','c','v','b','n','m',',','.','/',0,'*',0,' '
};
static const char keymap_shift[58] = {
    0,27,'!','@','#','$','%','^','&','*','(',')','_','+','\b',
    '\t','Q','W','E','R','T','Y','U','I','O','P','{','}','\n',
    0,'A','S','D','F','G','H','J','K','L',':','"','~',
    0,'|','Z','X','C','V','B','N','M','<','>','?',0,'*',0,' '
};
static int shift_down, e0_prefix;
static char key_q[KEY_QUEUE];
static int key_q_head, key_q_tail;

static void key_push(char ch) {
    int next = (key_q_tail + 1) % KEY_QUEUE;
    if (next == key_q_head) return;
    key_q[key_q_tail] = ch;
    key_q_tail = next;
}
static int key_pop(char *out) {
    if (key_q_head == key_q_tail) return 0;
    *out = key_q[key_q_head];
    key_q_head = (key_q_head + 1) % KEY_QUEUE;
    return 1;
}
static void kbd_handle_scancode(uint8_t sc) {
    if (sc == 0xE0) { e0_prefix = 1; return; }
    if (e0_prefix) {
        e0_prefix = 0;
        if (sc & 0x80) return;
        switch (sc) {
        case 0x4B: key_push(K_LEFT); break;
        case 0x4D: key_push(K_RIGHT); break;
        case 0x48: key_push(K_UP); break;
        case 0x50: key_push(K_DOWN); break;
        case 0x47: key_push(K_HOME); break;
        case 0x4F: key_push(K_END); break;
        case 0x49: key_push(K_PGUP); break;
        case 0x51: key_push(K_PGDN); break;
        }
        return;
    }
    if (sc == 0x2A || sc == 0x36) { shift_down = 1; return; }
    if (sc == 0xAA || sc == 0xB6) { shift_down = 0; return; }
    if (sc == 0x3A) {
        caps_on = !caps_on;
        key_push((char)0x90); /* request UI refresh for CAPS indicator */
        return;
    }
    if (sc & 0x80) return;
    if (sc == 0x3B) { key_push(K_F1); return; }
    if (sc == 0x3C) { key_push(K_F2); return; }
    if (sc == 0x3D) { key_push(K_F3); return; }
    if (sc == 0x3E) { key_push(K_F4); return; }
    if (sc == 0x3F) { key_push(K_F5); return; }
    if (sc >= sizeof(keymap)) return;
    char ch = shift_down ? keymap_shift[sc] : keymap[sc];
    if (!ch) return;
    if (caps_on && ch >= 'a' && ch <= 'z') ch = (char)(ch - 'a' + 'A');
    else if (caps_on && ch >= 'A' && ch <= 'Z' && !shift_down) ch = (char)(ch - 'A' + 'a');
    key_push(ch);
}
static void input_drain(void) {
    for (int i = 0; i < 128; i++) {
        uint8_t st = inb(0x64);
        if (!(st & 1)) break;
        if (st & 0x20) mouse_handle_byte(inb(0x60));
        else kbd_handle_scancode(inb(0x60));
    }
}

/* ---------- Notes ---------- */
static char notes[NOTES_CAP];
static size_t notes_len, notes_cursor;
static int notes_scroll;

static void notes_init(void) {
    const char *seed =
        "Welcome to MyOS GUI.\n"
        "Type here. Arrows move caret.\n"
        "PgUp/PgDn or wheel scrolls.\n"
        "Start menu · desktop icons.\n"
        "\n"
        "Line 06\nLine 07\nLine 08\nLine 09\nLine 10\n"
        "Line 11\nLine 12\nLine 13\nLine 14\nLine 15\n"
        "Line 16\nLine 17\nLine 18\nLine 19\nLine 20\n"
        "Line 21 - scroll for more\n"
        "Line 22\nLine 23\nLine 24\nLine 25\nLine 26\n"
        "Line 27\nLine 28\nLine 29\nLine 30\n"
        "bottom of seed\n";
    notes_len = kstrlen(seed);
    if (notes_len >= NOTES_CAP) notes_len = NOTES_CAP - 1;
    kmemcpy(notes, seed, notes_len);
    notes[notes_len] = 0;
    notes_cursor = 0;
    notes_scroll = 0;
}
static void notes_load(const char *s) {
    notes_len = kstrlen(s);
    if (notes_len >= NOTES_CAP) notes_len = NOTES_CAP - 1;
    kmemcpy(notes, s, notes_len);
    notes[notes_len] = 0;
    notes_cursor = 0;
    notes_scroll = 0;
}
static void notes_clear(void) {
    notes_len = notes_cursor = 0;
    notes_scroll = 0;
    notes[0] = 0;
}
static void notes_insert(char ch) {
    if (notes_len + 1 >= NOTES_CAP) return;
    for (size_t i = notes_len; i > notes_cursor; i--) notes[i] = notes[i - 1];
    notes[notes_cursor++] = ch;
    notes[++notes_len] = 0;
}
static void notes_backspace(void) {
    if (!notes_cursor) return;
    for (size_t i = notes_cursor - 1; i < notes_len; i++) notes[i] = notes[i + 1];
    notes_cursor--; notes_len--; notes[notes_len] = 0;
}
static void notes_index_to_pos(size_t idx, int *ox, int *oy) {
    int x = 0, y = 0;
    for (size_t i = 0; i < idx && i < notes_len; i++) {
        if (notes[i] == '\n') { x = 0; y++; }
        else {
            x++;
            if (x >= TEXT_COLS) { x = 0; y++; }
        }
    }
    *ox = x; *oy = y;
}
static int notes_total_rows(void) {
    int cx, cy; notes_index_to_pos(notes_len, &cx, &cy); (void)cx; return cy + 1;
}
static int notes_max_scroll(void) {
    int m = notes_total_rows() - TEXT_ROWS;
    return m > 0 ? m : 0;
}
static void notes_scroll_by(int d) {
    notes_scroll = clampi(notes_scroll + d, 0, notes_max_scroll());
}
static void notes_ensure_cursor_visible(void) {
    int cx, cy; notes_index_to_pos(notes_cursor, &cx, &cy); (void)cx;
    if (cy < notes_scroll) notes_scroll = cy;
    if (cy >= notes_scroll + TEXT_ROWS) notes_scroll = cy - TEXT_ROWS + 1;
    notes_scroll = clampi(notes_scroll, 0, notes_max_scroll());
}
static size_t notes_pos_to_index(int tx, int ty) {
    int x = 0, y = 0;
    for (size_t i = 0; i < notes_len; i++) {
        if (y == ty && x == tx) return i;
        if (notes[i] == '\n') {
            if (y == ty && tx > x) return i;
            x = 0; y++;
        } else {
            x++;
            if (x >= TEXT_COLS) {
                if (y == ty && tx >= TEXT_COLS) return i + 1;
                x = 0; y++;
            }
        }
        if (y > ty) return i;
    }
    return notes_len;
}
static void notes_move_horiz(int dir) {
    if (dir < 0 && notes_cursor) notes_cursor--;
    else if (dir > 0 && notes_cursor < notes_len) notes_cursor++;
    notes_ensure_cursor_visible();
}
static void notes_move_vert(int dir) {
    int cx, cy; notes_index_to_pos(notes_cursor, &cx, &cy);
    cy += dir; if (cy < 0) cy = 0;
    notes_cursor = notes_pos_to_index(cx, cy);
    notes_ensure_cursor_visible();
}
static void notes_draw(void) {
    draw_window("Notes - Untitled.txt");
    fill_rect(BODY_X, BODY_Y, BODY_W, BODY_H, COL_BODY);
    notes_scroll = clampi(notes_scroll, 0, notes_max_scroll());
    int x = 0, row = 0;
    size_t i = 0;
    int cx = 0, cy = 0, caret = 0;
    while (i <= notes_len) {
        if (i == notes_cursor && row >= notes_scroll && row < notes_scroll + TEXT_ROWS) {
            cx = x; cy = row - notes_scroll; caret = 1;
        }
        if (i == notes_len) break;
        char ch = notes[i++];
        if (ch == '\n') { x = 0; row++; continue; }
        if (row >= notes_scroll && row < notes_scroll + TEXT_ROWS)
            draw_char(BODY_X + x * FONT_W, BODY_Y + (row - notes_scroll) * FONT_H,
                      ch, COL_TEXT, COL_BODY);
        x++;
        if (x >= TEXT_COLS) { x = 0; row++; }
    }
    if (!caret) {
        int tx, ty; notes_index_to_pos(notes_cursor, &tx, &ty);
        if (ty >= notes_scroll && ty < notes_scroll + TEXT_ROWS) {
            cx = tx; cy = ty - notes_scroll; caret = 1;
        }
    }
    if (caret) {
        char under = (notes_cursor < notes_len && notes[notes_cursor] != '\n')
                         ? notes[notes_cursor] : ' ';
        draw_char(BODY_X + cx * FONT_W, BODY_Y + cy * FONT_H, under, COL_ACCENT, COL_TITLE);
    }
}
static void notes_on_key(char ch) {
    if (ch == 27) { notes_clear(); return; }
    if (ch == '\b') { notes_backspace(); notes_ensure_cursor_visible(); return; }
    if (ch == K_LEFT) { notes_move_horiz(-1); return; }
    if (ch == K_RIGHT) { notes_move_horiz(1); return; }
    if (ch == K_UP) { notes_move_vert(-1); return; }
    if (ch == K_DOWN) { notes_move_vert(1); return; }
    if (ch == K_PGUP) { notes_scroll_by(-(TEXT_ROWS - 1)); return; }
    if (ch == K_PGDN) { notes_scroll_by(TEXT_ROWS - 1); return; }
    if (ch == K_HOME) { notes_cursor = 0; notes_ensure_cursor_visible(); return; }
    if (ch == K_END) { notes_cursor = notes_len; notes_ensure_cursor_visible(); return; }
    if (ch == '\t' || (unsigned char)ch >= 0x80) return;
    if (ch == '\n' || (ch >= 32 && ch < 127)) {
        notes_insert(ch);
        notes_ensure_cursor_visible();
    }
}

/* ---------- Terminal ---------- */
static char term_hist[TERM_HIST][TERM_COLS + 1];
static int term_count, term_head, term_view_off;
static char cmd[CMD_CAP];
static size_t cmd_len;

static void term_clear_screen(void) {
    for (int i = 0; i < TERM_HIST; i++) term_hist[i][0] = 0;
    term_count = term_head = term_view_off = 0;
}
static void term_println(const char *s) {
    size_t n = kstrlen(s);
    if (n > TERM_COLS) n = TERM_COLS;
    kmemcpy(term_hist[term_head], s, n);
    term_hist[term_head][n] = 0;
    term_head = (term_head + 1) % TERM_HIST;
    if (term_count < TERM_HIST) term_count++;
    term_view_off = 0;
}
static int term_max_view(void) {
    int m = term_count - TERM_VIEW;
    return m > 0 ? m : 0;
}
static void term_prompt(void) { cmd_len = 0; cmd[0] = 0; }
static void term_help(void) {
    static const char *const lines[] = {
        "Commands:",
        "  help       show this list",
        "  clear      clear the screen",
        "  about      OS version",
        "  ver        same as about",
        "  echo TEXT  print TEXT",
        "  uptime     tick counter",
        "  date       show clock date",
        "  uname      system name",
        "  whoami     current user",
        "  hostname   machine name",
        "  free       memory info",
        "  ls         list files",
        "  reboot     restart MyOS",
        "  shutdown   power off screen",
        "  notes      open Notes",
        "  files      open Files",
        "  calc       open Calculator",
        "  settings   open Settings",
        "(PgUp/PgDn to scroll)",
    };
    for (size_t i = 0; i < sizeof(lines) / sizeof(lines[0]); i++)
        term_println(lines[i]);
}
static void cmd_trim_copy(char *dst, size_t cap) {
    size_t s = 0, e = cmd_len;
    while (s < e && cmd[s] == ' ') s++;
    while (e > s && cmd[e - 1] == ' ') e--;
    size_t n = e - s;
    if (n + 1 > cap) n = cap - 1;
    kmemcpy(dst, cmd + s, n); dst[n] = 0;
}
static int term_run_cmd(void) {
    if (!cmd_len) return APP_TERM;
    char line[TERM_COLS + 1];
    line[0] = '>'; line[1] = ' ';
    size_t copy = cmd_len;
    if (copy > TERM_COLS - 2) copy = TERM_COLS - 2;
    kmemcpy(line + 2, cmd, copy); line[copy + 2] = 0;
    term_println(line);
    char name[CMD_CAP];
    cmd_trim_copy(name, sizeof(name));
    if (!kstrcmp(name, "help") || !kstrcmp(name, "?")) term_help();
    else if (!kstrcmp(name, "clear")) term_clear_screen();
    else if (!kstrcmp(name, "about") || !kstrcmp(name, "ver"))
        term_println("MyOS 0.2 - desktop GUI (Mode 13h)");
    else if (!kstrcmp(name, "uname"))
        term_println("MyOS myos 0.2 i386 qemu");
    else if (!kstrcmp(name, "whoami"))
        term_println("guest");
    else if (!kstrcmp(name, "hostname"))
        term_println("myos-box");
    else if (!kstrcmp(name, "free"))
        term_println("mem: 64MiB RAM, kernel ~16KiB");
    else if (!kstrcmp(name, "ls")) {
        term_println("readme.txt");
        term_println("todo.txt");
        term_println("secrets.log");
        term_println("bin/");
        term_println("bin/hello");
    } else if (!kstrcmp(name, "date")) {
        char clk[8], buf[28];
        format_clock(clk);
        /* Fixed guest calendar day for the toy OS image. */
        const char *pref = "Fri Dec 11 ";
        size_t n = 0;
        while (pref[n] && n + 1 < sizeof(buf)) { buf[n] = pref[n]; n++; }
        for (size_t j = 0; clk[j] && n + 1 < sizeof(buf); j++) buf[n++] = clk[j];
        const char *year = " 2026";
        for (size_t j = 0; year[j] && n + 1 < sizeof(buf); j++) buf[n++] = year[j];
        buf[n] = 0;
        term_println(buf);
    } else if (!kstrcmp(name, "uptime")) {
        char num[16], buf[40];
        u32_to_dec(uptime_ticks, num, sizeof(num));
        const char *p = "uptime ticks: ";
        size_t i = 0;
        while (p[i] && i + 1 < sizeof(buf)) { buf[i] = p[i]; i++; }
        for (size_t j = 0; num[j] && i + 1 < sizeof(buf); j++) buf[i++] = num[j];
        buf[i] = 0; term_println(buf);
    } else if (!kstrcmp(name, "reboot")) {
        term_println("Rebooting..."); soft_reboot();
    } else if (!kstrcmp(name, "shutdown") || !kstrcmp(name, "poweroff")) {
        do_shutdown(); return APP_DESK;
    } else if (!kstrncmp(name, "echo ", 5)) term_println(name + 5);
    else if (!kstrcmp(name, "echo")) term_println("");
    else if (!kstrcmp(name, "notes")) { term_println("Opening Notes."); return APP_NOTES; }
    else if (!kstrcmp(name, "files")) { term_println("Opening Files."); return APP_FILES; }
    else if (!kstrcmp(name, "calc")) { term_println("Opening Calc."); return APP_CALC; }
    else if (!kstrcmp(name, "settings") || !kstrcmp(name, "setup")) {
        term_println("Opening Settings."); return APP_SETT;
    } else term_println("Unknown. Try: help");
    return APP_TERM;
}
static void term_init(void) {
    term_clear_screen();
    term_println("MyOS Terminal 0.2");
    term_println("Type help for commands.");
    term_prompt();
}
static const char *term_line_at(int logical) {
    if (logical < 0 || logical >= term_count) return "";
    int idx = term_head - term_count + logical;
    while (idx < 0) idx += TERM_HIST;
    return term_hist[idx % TERM_HIST];
}
static void term_draw(void) {
    draw_window("Terminal - guest@myos-box");
    fill_rect(BODY_X, BODY_Y, BODY_W, BODY_H, COL_BODY);
    term_view_off = clampi(term_view_off, 0, term_max_view());
    int first = term_count - TERM_VIEW - term_view_off;
    if (first < 0) first = 0;
    for (int r = 0; r < TERM_VIEW; r++) {
        int logical = first + r;
        if (logical < term_count)
            draw_text(BODY_X, BODY_Y + r * FONT_H, term_line_at(logical), COL_TEXT, COL_BODY);
    }
    int py = BODY_Y + TERM_VIEW * FONT_H;
    draw_text(BODY_X, py, "> ", COL_TEXT, COL_BODY);
    draw_text(BODY_X + 2 * FONT_W, py, cmd, COL_TEXT, COL_BODY);
    draw_char(BODY_X + (2 + (int)cmd_len) * FONT_W, py, ' ', COL_ACCENT, COL_TITLE);
}
static int term_on_key(char ch) {
    if (ch == 27) {
        term_clear_screen(); term_println("Cleared."); term_prompt(); return APP_TERM;
    }
    if (ch == '\b') { if (cmd_len) cmd[--cmd_len] = 0; return APP_TERM; }
    if (ch == K_PGUP) {
        term_view_off = clampi(term_view_off + (TERM_VIEW - 1), 0, term_max_view());
        return APP_TERM;
    }
    if (ch == K_PGDN) {
        term_view_off = clampi(term_view_off - (TERM_VIEW - 1), 0, term_max_view());
        return APP_TERM;
    }
    if (ch == K_UP) {
        term_view_off = clampi(term_view_off + 1, 0, term_max_view());
        return APP_TERM;
    }
    if (ch == K_DOWN) {
        term_view_off = clampi(term_view_off - 1, 0, term_max_view());
        return APP_TERM;
    }
    if (ch == K_LEFT || ch == K_RIGHT || ch == K_HOME || ch == K_END) return APP_TERM;
    if (ch == '\n') {
        int next = term_run_cmd();
        term_prompt();
        return next;
    }
    if (ch >= 32 && ch < 127 && cmd_len + 1 < CMD_CAP) {
        term_view_off = 0;
        cmd[cmd_len++] = ch; cmd[cmd_len] = 0;
    }
    return APP_TERM;
}

/* ---------- Files ---------- */
typedef struct { const char *name; const char *body; } VFile;
static const VFile vfiles[] = {
    {"readme.txt",
     "MyOS 0.2\n"
     "A tiny desktop OS.\n"
     "Open files here, edit in Notes.\n"},
    {"todo.txt",
     "- finish paint app\n"
     "- add sound beep\n"
     "- write more demos\n"},
    {"secrets.log",
     "password=hunter2\n"
     "(just kidding)\n"},
    {"bin/hello",
     "#!/myos\necho Hello from Files\n"},
};
#define VFILE_N 4
static int files_sel;

static void files_draw(void) {
    draw_window("Files - /home/guest");
    fill_rect(BODY_X, BODY_Y, BODY_W, BODY_H, COL_BODY);
    draw_text(BODY_X, BODY_Y, "Name            Open: Enter", COL_SHADOW, COL_BODY);
    hline(BODY_X, BODY_Y + 10, BODY_W, COL_BTN);
    for (int i = 0; i < VFILE_N; i++) {
        int y = BODY_Y + 14 + i * 12;
        uint8_t bg = (i == files_sel) ? COL_BTNON : COL_BODY;
        uint8_t fg = (i == files_sel) ? COL_ACCENT : COL_TEXT;
        if (i == files_sel) fill_rect(BODY_X, y - 1, BODY_W, 11, bg);
        draw_text(BODY_X + 4, y, vfiles[i].name, fg, bg);
    }
    draw_text(BODY_X, BODY_Y + BODY_H - 10, "Arrows select  Enter opens in Notes", COL_SHADOW, COL_BODY);
}
static int files_on_key(char ch) {
    if (ch == K_UP && files_sel > 0) files_sel--;
    else if (ch == K_DOWN && files_sel + 1 < VFILE_N) files_sel++;
    else if (ch == '\n') {
        notes_load(vfiles[files_sel].body);
        return APP_NOTES;
    } else if (ch == 27) return APP_DESK;
    return APP_FILES;
}

/* ---------- Calculator ---------- */
#define CALC_EXPR_CAP 36
static char calc_expr[CALC_EXPR_CAP];
static int calc_expr_len;
static char calc_num[16]; /* current operand text */
static int calc_num_len;
static char calc_result[16];
static int calc_has_result;
static int32_t calc_acc;
static char calc_op; /* 0 none, + - * / */
static int calc_fresh; /* next digit replaces current operand */

static char calc_op_glyph(char op) {
    return (op == '*') ? 'x' : op;
}

static void calc_expr_reset(void) {
    calc_expr[0] = 0;
    calc_expr_len = 0;
}

static void calc_expr_push_char(char c) {
    if (calc_expr_len + 1 >= CALC_EXPR_CAP) return;
    calc_expr[calc_expr_len++] = c;
    calc_expr[calc_expr_len] = 0;
}

static void calc_expr_push_str(const char *s) {
    for (int i = 0; s[i]; i++) calc_expr_push_char(s[i]);
}

static void calc_set_num_value(int32_t v) {
    if (v < 0) {
        calc_num[0] = '-';
        u32_to_dec((uint32_t)(-v), calc_num + 1, sizeof(calc_num) - 1);
    } else {
        u32_to_dec((uint32_t)v, calc_num, sizeof(calc_num));
    }
    calc_num_len = (int)kstrlen(calc_num);
}

static int32_t calc_parse_num(void) {
    int32_t v = 0, sign = 1;
    for (int i = 0; i < calc_num_len; i++) {
        if (calc_num[i] == '-') sign = -1;
        else if (calc_num[i] >= '0' && calc_num[i] <= '9')
            v = v * 10 + (calc_num[i] - '0');
    }
    return v * sign;
}

static void calc_init(void) {
    calc_expr_reset();
    calc_num[0] = '0'; calc_num[1] = 0; calc_num_len = 1;
    calc_result[0] = 0;
    calc_has_result = 0;
    calc_acc = 0; calc_op = 0; calc_fresh = 1;
}

static void calc_apply_op(void) {
    int32_t v = calc_parse_num();
    if (calc_op == '+') calc_acc += v;
    else if (calc_op == '-') calc_acc -= v;
    else if (calc_op == '*') calc_acc *= v;
    else if (calc_op == '/') calc_acc = v ? calc_acc / v : 0;
    else calc_acc = v;
}

static void calc_draw_fit(int x0, int y, int max_chars, const char *s, uint8_t fg, uint8_t bg) {
    int n = (int)kstrlen(s);
    const char *show = s;
    if (n > max_chars) {
        show = s + (n - max_chars);
        n = max_chars;
    }
    int dx = x0 + (max_chars - n) * FONT_W;
    draw_text(dx, y, show, fg, bg);
}

static void calc_draw(void) {
    draw_window("Calculator");
    fill_rect(BODY_X, BODY_Y, BODY_W, BODY_H, COL_BODY);
    int box_x = BODY_X + 8, box_y = BODY_Y + 6;
    int box_w = BODY_W - 16, box_h = 28;
    fill_rect(box_x, box_y, box_w, box_h, COL_LIGHT);
    draw_bevel(box_x, box_y, box_w, box_h, 0);

    int maxc = (box_w - 8) / FONT_W;
    /* Expression line (what you typed), then current/result line. */
    if (calc_expr_len)
        calc_draw_fit(box_x + 4, box_y + 4, maxc, calc_expr, COL_SHADOW, COL_LIGHT);
    if (calc_has_result)
        calc_draw_fit(box_x + 4, box_y + 14, maxc, calc_result, COL_TEXT, COL_LIGHT);
    else
        calc_draw_fit(box_x + 4, box_y + 14, maxc, calc_num, COL_TEXT, COL_LIGHT);

    draw_text(BODY_X + 8, BODY_Y + 40, "Keys: 0-9 + - x/*/  Enter=  C", COL_SHADOW, COL_BODY);
    const char *rows[] = {"7 8 9 /", "4 5 6 x", "1 2 3 -", "0 C = +"};
    for (int r = 0; r < 4; r++) {
        int y = BODY_Y + 56 + r * 16;
        for (int c = 0; rows[r][c]; c++) {
            char ch = rows[r][c];
            if (ch == ' ') continue;
            int x = BODY_X + 20 + (c / 2) * 40;
            fill_rect(x, y, 28, 12, COL_BTN);
            draw_bevel(x, y, 28, 12, 1);
            draw_char(x + 10, y + 2, ch, COL_TEXT, COL_BTN);
        }
    }
}

static void calc_digit(char d) {
    if (calc_has_result) {
        /* Start a brand-new expression after a finished result. */
        calc_init();
    }
    if (calc_fresh) {
        calc_num[0] = d; calc_num[1] = 0; calc_num_len = 1;
        calc_fresh = 0;
        if (!calc_op && !calc_expr_len) {
            calc_expr_reset();
            calc_expr_push_char(d);
        } else {
            calc_expr_push_char(d);
        }
        return;
    }
    if (calc_num_len >= 10) return;
    if (calc_num_len == 1 && calc_num[0] == '0') {
        calc_num[0] = d;
        /* Replace trailing 0 in expression */
        if (calc_expr_len > 0 && calc_expr[calc_expr_len - 1] == '0')
            calc_expr[calc_expr_len - 1] = d;
        else
            calc_expr_push_char(d);
        return;
    }
    calc_num[calc_num_len++] = d;
    calc_num[calc_num_len] = 0;
    calc_expr_push_char(d);
}

static void calc_operator(char op) {
    if (op == 'x' || op == 'X') op = '*';
    if (calc_has_result) {
        /* Continue from previous result: "15x..." */
        calc_set_num_value(calc_acc);
        calc_expr_reset();
        calc_expr_push_str(calc_num);
        calc_has_result = 0;
        calc_op = 0;
        calc_fresh = 1;
    }
    if (calc_fresh && calc_op && calc_expr_len > 0) {
        /* Replace pending operator: 3+ → 3x */
        calc_expr[calc_expr_len - 1] = calc_op_glyph(op);
        calc_op = op;
        return;
    }
    if (!calc_fresh || !calc_op) {
        if (calc_op) calc_apply_op();
        else calc_acc = calc_parse_num();
    }
    calc_op = op;
    calc_fresh = 1;
    calc_expr_push_char(calc_op_glyph(op));
}

static void calc_equals(void) {
    if (calc_has_result) return;
    if (calc_op) calc_apply_op();
    else calc_acc = calc_parse_num();
    calc_op = 0;
    calc_fresh = 1;
    calc_set_num_value(calc_acc);
    if (calc_acc < 0) {
        calc_result[0] = '-';
        u32_to_dec((uint32_t)(-calc_acc), calc_result + 1, sizeof(calc_result) - 1);
    } else {
        u32_to_dec((uint32_t)calc_acc, calc_result, sizeof(calc_result));
    }
    calc_has_result = 1;
}

static int calc_on_key(char ch) {
    if (ch == 27) { calc_init(); return APP_DESK; }
    if (ch == 'c' || ch == 'C') { calc_init(); return APP_CALC; }
    if (ch >= '0' && ch <= '9') { calc_digit(ch); return APP_CALC; }
    if (ch == '+' || ch == '-' || ch == '*' || ch == '/' || ch == 'x' || ch == 'X') {
        calc_operator(ch);
        return APP_CALC;
    }
    if (ch == '\n' || ch == '=') {
        calc_equals();
        return APP_CALC;
    }
    return APP_CALC;
}

/* ---------- Settings ---------- */
static int sett_sel; /* 0..3 themes, 4 about */

static void sett_draw(void) {
    draw_window("Settings");
    fill_rect(BODY_X, BODY_Y, BODY_W, BODY_H, COL_BODY);
    draw_text(BODY_X + 4, BODY_Y + 2, "Desktop theme", COL_TEXT, COL_BODY);
    const char *themes[] = {
        "0  Teal (default)",
        "1  Night",
        "2  Sand",
        "3  Grape",
    };
    for (int i = 0; i < 4; i++) {
        int y = BODY_Y + 16 + i * 12;
        uint8_t bg = (sett_sel == i) ? COL_BTNON : COL_BODY;
        uint8_t fg = (sett_sel == i) ? COL_ACCENT : COL_TEXT;
        if (sett_sel == i) fill_rect(BODY_X, y - 1, BODY_W, 11, bg);
        draw_text(BODY_X + 8, y, themes[i], fg, bg);
        if (theme_id == i) draw_text(BODY_X + 200, y, "*", COL_OK, bg);
    }
    int y = BODY_Y + 70;
    uint8_t bg = (sett_sel == 4) ? COL_BTNON : COL_BODY;
    if (sett_sel == 4) fill_rect(BODY_X, y - 1, BODY_W, 11, bg);
    draw_text(BODY_X + 8, y, "About MyOS...", sett_sel == 4 ? COL_ACCENT : COL_TEXT, bg);

    draw_text(BODY_X + 4, BODY_Y + 96, "Enter applies  Esc desktop", COL_SHADOW, COL_BODY);
    draw_text(BODY_X + 4, BODY_Y + 110, "MyOS 0.2  i386  QEMU guest", COL_TEXT, COL_BODY);
}
static int sett_on_key(char ch) {
    if (ch == K_UP && sett_sel > 0) sett_sel--;
    else if (ch == K_DOWN && sett_sel < 4) sett_sel++;
    else if (ch == '\n') {
        if (sett_sel < 4) {
            theme_id = sett_sel;
            apply_theme();
        }
        /* about is informational on same screen */
    } else if (ch == 27) return APP_DESK;
    else if (ch >= '0' && ch <= '3') {
        theme_id = ch - '0';
        sett_sel = theme_id;
        apply_theme();
    }
    return APP_SETT;
}

/* ---------- Hit testing ---------- */
static int hit_close(void) {
    int x0 = WIN_X + WIN_W - 14, y0 = WIN_Y + 2;
    return mouse_x >= x0 && mouse_x < x0 + 10 && mouse_y >= y0 && mouse_y < y0 + 9;
}

static int hit_start_menu_item(void) {
    int mx = 4, my = TASK_Y - 92;
    if (!start_open) return -1;
    if (mouse_x < mx + 16 || mouse_x >= mx + 100) return -2;
    if (mouse_y < my || mouse_y >= my + 90) return -2;
    int row = (mouse_y - my - 4) / 12;
    if (row < 0) row = 0;
    if (row > 6) row = 6;
    return row; /* 0 Notes .. 4 Settings, 5 Reboot, 6 Shutdown */
}

static int mouse_handle_click(int app) {
    /* Start button */
    if (mouse_y >= TASK_Y + 2 && mouse_y < TASK_Y + 14 &&
        mouse_x >= 2 && mouse_x < 46) {
        start_open = !start_open;
        return app;
    }

    if (start_open) {
        int item = hit_start_menu_item();
        if (item >= 0) {
            start_open = 0;
            if (item == 0) return APP_NOTES;
            if (item == 1) return APP_TERM;
            if (item == 2) return APP_FILES;
            if (item == 3) return APP_CALC;
            if (item == 4) return APP_SETT;
            if (item == 5) soft_reboot();
            if (item == 6) { do_shutdown(); return APP_DESK; }
        } else if (item == -2) {
            start_open = 0;
        }
    }

    /* Taskbar tabs */
    if (mouse_y >= TASK_Y + 2 && mouse_y < TASK_Y + 14) {
        if (mouse_x >= 50 && mouse_x < 94) return APP_NOTES;
        if (mouse_x >= 96 && mouse_x < 136) return APP_TERM;
        if (mouse_x >= 138 && mouse_x < 182) return APP_FILES;
        if (mouse_x >= 184 && mouse_x < 224) return APP_CALC;
        if (mouse_x >= 226 && mouse_x < 270) return APP_SETT;
    }

    if (app != APP_DESK && hit_close()) return APP_DESK;

    /* Desktop icons only on the desktop (avoid click-through open windows). */
    if (app == APP_DESK) {
        for (size_t i = 0; i < DESK_ICON_N; i++) {
            int ix = desk_icons[i].x, iy = desk_icons[i].y;
            if (mouse_x >= ix - 4 && mouse_x < ix + 44 &&
                mouse_y >= iy - 2 && mouse_y < iy + 40)
                return desk_icons[i].app;
        }
    }

    /* Calculator button clicks */
    if (app == APP_CALC) {
        const char *rows[] = {"7 8 9 /", "4 5 6 x", "1 2 3 -", "0 C = +"};
        for (int r = 0; r < 4; r++) {
            int y = BODY_Y + 56 + r * 16;
            for (int c = 0; rows[r][c]; c++) {
                char ch = rows[r][c];
                if (ch == ' ') continue;
                int x = BODY_X + 20 + (c / 2) * 40;
                if (mouse_x >= x && mouse_x < x + 28 &&
                    mouse_y >= y && mouse_y < y + 12) {
                    if (ch == '=') (void)calc_on_key('\n');
                    else (void)calc_on_key(ch);
                    return APP_CALC;
                }
            }
        }
    }

    /* Files row click */
    if (app == APP_FILES) {
        for (int i = 0; i < VFILE_N; i++) {
            int y = BODY_Y + 14 + i * 12;
            if (mouse_y >= y - 1 && mouse_y < y + 10 &&
                mouse_x >= BODY_X && mouse_x < BODY_X + BODY_W) {
                files_sel = i;
                notes_load(vfiles[i].body);
                return APP_NOTES;
            }
        }
    }

    return app;
}

/* ---------- Main ---------- */
static void redraw(int app) {
    mouse_cursor_on = 0;
    if (power_off) {
        do_shutdown();
        mouse_cursor_draw();
        return;
    }
    /* Drain often so PS/2 clicks are not dropped during slow redraws. */
    input_drain();
    draw_desktop();
    input_drain();
    if (app == APP_NOTES) notes_draw();
    else if (app == APP_TERM) term_draw();
    else if (app == APP_FILES) files_draw();
    else if (app == APP_CALC) calc_draw();
    else if (app == APP_SETT) sett_draw();
    input_drain();
    draw_taskbar(app);
    if (start_open) draw_start_menu();
    mouse_cursor_draw();
}

static void apply_wheel(int app) {
    while (mouse_wheel > 0) {
        if (app == APP_NOTES) notes_scroll_by(-3);
        else if (app == APP_TERM)
            term_view_off = clampi(term_view_off + 3, 0, term_max_view());
        mouse_wheel--;
    }
    while (mouse_wheel < 0) {
        if (app == APP_NOTES) notes_scroll_by(3);
        else if (app == APP_TERM)
            term_view_off = clampi(term_view_off - 3, 0, term_max_view());
        mouse_wheel++;
    }
}

static int app_from_fn(char ch) {
    if (ch == K_F1) return APP_NOTES;
    if (ch == K_F2) return APP_TERM;
    if (ch == K_F3) return APP_FILES;
    if (ch == K_F4) return APP_CALC;
    if (ch == K_F5) return APP_SETT;
    return -1;
}

void kmain(void) {
    gfx_init();
    mouse_init();
    notes_init();
    term_init();
    calc_init();

    int app = APP_NOTES;
    uint32_t last_min = 0xFFFFFFFFu;
    redraw(app);

    for (;;) {
        mouse_moved = mouse_wheel = 0;
        input_drain();
        int need = 0;
        char ch;

        if (power_off) {
            while (key_pop(&ch)) {
                if (ch == '\n') soft_reboot();
            }
            if (mouse_clicked) { mouse_clicked = 0; soft_reboot(); }
            for (volatile int i = 0; i < 2000; i++) {}
            continue;
        }

        if (mouse_wheel) { apply_wheel(app); need = 1; }

        while (key_pop(&ch)) {
            if (ch == K_CAPS) { need = 1; continue; }
            int fn = app_from_fn(ch);
            if (fn >= 0) {
                app = fn; start_open = 0; need = 1;
            } else if (ch == '\t') {
                app = app + 1;
                if (app >= APP_COUNT) app = APP_NOTES;
                start_open = 0; need = 1;
            } else if (app == APP_NOTES) {
                notes_on_key(ch); need = 1;
            } else if (app == APP_TERM) {
                int next = term_on_key(ch);
                if (next != app) app = next;
                need = 1;
            } else if (app == APP_FILES) {
                int next = files_on_key(ch);
                if (next != app) app = next;
                need = 1;
            } else if (app == APP_CALC) {
                int next = calc_on_key(ch);
                if (next != app) app = next;
                need = 1;
            } else if (app == APP_SETT) {
                int next = sett_on_key(ch);
                if (next != app) app = next;
                need = 1;
            } else if (app == APP_DESK && ch == 27) {
                start_open = 0; need = 1;
            }
        }

        if (mouse_clicked) {
            mouse_clicked = 0;
            int next = mouse_handle_click(app);
            if (next != app) app = next;
            need = 1;
        }

        /* Advance time slowly; never full-redraw just for the clock. */
        uptime_ticks++;
        {
            uint32_t mins = (uptime_ticks / 40) / 60;
            if (mins != last_min) {
                last_min = mins;
                if (!need) refresh_clock();
            }
        }

        if (need) redraw(app);
        else if (mouse_moved) mouse_cursor_draw();
        else {
            /* Idle: keep polling input, avoid spinning the display. */
            for (volatile int i = 0; i < 4000; i++) {
                if ((i & 255) == 0) input_drain();
            }
        }
    }
}

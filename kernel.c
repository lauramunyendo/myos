#include <stdint.h>

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA ((volatile uint16_t *)0xB8000)

static int cursor_row = 0;
static int cursor_col = 0;
static uint8_t color = 0x0F;   // white on black

// ---------- Port input/output ----------
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

static inline uint8_t inb(uint16_t port) {
    uint8_t ret;
    __asm__ volatile ("inb %1, %0" : "=a"(ret) : "Nd"(port));
    return ret;
}

// ---------- Screen ----------
static void update_cursor(void) {
    uint16_t pos = cursor_row * VGA_WIDTH + cursor_col;
    outb(0x3D4, 0x0F);
    outb(0x3D5, pos & 0xFF);
    outb(0x3D4, 0x0E);
    outb(0x3D5, (pos >> 8) & 0xFF);
}

void set_color(uint8_t c) {
    color = c;
}

void clear_screen(void) {
    for (int i = 0; i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA[i] = (uint16_t)' ' | (color << 8);
    }
    cursor_row = 0;
    cursor_col = 0;
    update_cursor();
}

static void scroll(void) {
    for (int i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) {
        VGA[i] = VGA[i + VGA_WIDTH];
    }
    for (int i = VGA_WIDTH * (VGA_HEIGHT - 1); i < VGA_WIDTH * VGA_HEIGHT; i++) {
        VGA[i] = (uint16_t)' ' | (color << 8);
    }
    cursor_row = VGA_HEIGHT - 1;
}

static void new_line(void) {
    cursor_col = 0;
    cursor_row++;
    if (cursor_row >= VGA_HEIGHT) {
        scroll();
    }
}

void put_char(char c) {
    if (c == '\n') {
        new_line();
    } else {
        VGA[cursor_row * VGA_WIDTH + cursor_col] = (uint16_t)c | (color << 8);
        cursor_col++;
        if (cursor_col >= VGA_WIDTH) {
            new_line();
        }
    }
    update_cursor();
}

// Remove the character before the cursor (used by Backspace)
static void erase_char(void) {
    if (cursor_col > 0) {
        cursor_col--;
    } else if (cursor_row > 0) {
        cursor_row--;
        cursor_col = VGA_WIDTH - 1;
    }
    VGA[cursor_row * VGA_WIDTH + cursor_col] = (uint16_t)' ' | (color << 8);
    update_cursor();
}

void print_string(const char *s) {
    for (int i = 0; s[i] != '\0'; i++) {
        put_char(s[i]);
    }
}

void print_int(int n) {
    char buf[12];
    int i = 0;
    if (n == 0) {
        put_char('0');
        return;
    }
    if (n < 0) {
        put_char('-');
        n = -n;
    }
    while (n > 0) {
        buf[i++] = '0' + (n % 10);
        n /= 10;
    }
    while (i > 0) {
        put_char(buf[--i]);
    }
}

// ---------- Keyboard ----------
// Maps keyboard "scancodes" (the number sent when a key is pressed)
// to characters. Only the most common keys are included.
static const char scancode_map[] = {
    0,    0,   '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', '\b', '\t',
    'q',  'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0,
    'a',  's', 'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0,  '\\',
    'z',  'x', 'c', 'v', 'b', 'n', 'm', ',', '.', '/', 0,   '*', 0,   ' '
};

static int shift_down = 0;

// Wait for one key press and return its character
static char read_key(void) {
    for (;;) {
        // Bit 0 of port 0x64 says whether a key has been pressed
        if (!(inb(0x64) & 0x01)) {
            continue;
        }
        uint8_t code = inb(0x60);

        if (code == 0x2A || code == 0x36) { shift_down = 1; continue; }  // Shift pressed
        if (code == 0xAA || code == 0xB6) { shift_down = 0; continue; }  // Shift released
        if (code & 0x80) { continue; }                                   // other key released
        if (code >= sizeof(scancode_map)) { continue; }

        char c = scancode_map[code];
        if (c == 0) { continue; }

        if (shift_down && c >= 'a' && c <= 'z') {
            c = c - 'a' + 'A';   // make letters uppercase
        }
        return c;
    }
}

// ---------- Simple helpers ----------
static int streq(const char *a, const char *b) {
    int i = 0;
    while (a[i] != '\0' && b[i] != '\0') {
        if (a[i] != b[i]) {
            return 0;
        }
        i++;
    }
    return a[i] == b[i];
}

// ---------- Main ----------
void kmain(void) {
    clear_screen();

    set_color(0x0B);   // light cyan
    print_string("My OS - version 0.3 (keyboard)\n");
    set_color(0x0F);   // white
    print_string("Type something and press Enter.\n");
    print_string("Commands: clear\n\n");

    char line[80];
    int len = 0;

    print_string("> ");

    for (;;) {
        char c = read_key();

        if (c == '\n') {
            put_char('\n');
            line[len] = '\0';

            if (streq(line, "clear")) {
                clear_screen();
            } else if (len > 0) {
                set_color(0x0E);   // yellow
                print_string("You typed: ");
                print_string(line);
                put_char('\n');
                set_color(0x0F);
            }

            len = 0;
            print_string("> ");

        } else if (c == '\b') {
            if (len > 0) {
                len--;
                erase_char();
            }

        } else if (c >= 32 && c <= 126 && len < 79) {
            line[len++] = c;
            put_char(c);
        }
    }
}

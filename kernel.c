#include <stdint.h>

#define VGA_WIDTH  80
#define VGA_HEIGHT 25
#define VGA ((volatile uint16_t *)0xB8000)

static int cursor_row = 0;
static int cursor_col = 0;
static uint8_t color = 0x0F;   // white on black

// Send a byte to a hardware port (used to move the blinking cursor)
static inline void outb(uint16_t port, uint8_t val) {
    __asm__ volatile ("outb %0, %1" : : "a"(val), "Nd"(port));
}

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
    // Move every row up by one line
    for (int i = 0; i < VGA_WIDTH * (VGA_HEIGHT - 1); i++) {
        VGA[i] = VGA[i + VGA_WIDTH];
    }
    // Blank the bottom line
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

void kmain(void) {
    clear_screen();

    set_color(0x0A);   // light green
    print_string("My OS - version 0.2\n");

    set_color(0x0F);   // back to white
    print_string("Hello from my OS!\n\n");

    print_string("Counting: ");
    for (int i = 1; i <= 5; i++) {
        print_int(i);
        put_char(' ');
    }
    put_char('\n');

    print_string("1 + 2 + 3 + 4 + 5 = ");
    print_int(15);
}


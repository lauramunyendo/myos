#include <stdint.h>

#define VGA ((volatile uint16_t *)0xB8000)   // text screen memory

void kmain(void) {
    const char *msg = "Hello from my OS!";
    for (int i = 0; msg[i] != '\0'; i++) {
        VGA[i] = (uint16_t)msg[i] | (0x0F << 8);  // white text on black
    }
}

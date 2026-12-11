LLVM = $(shell brew --prefix llvm)
LLD = $(shell brew --prefix lld)
CC = $(LLVM)/bin/clang -target i386-elf
LD = $(LLD)/bin/ld.lld -m elf_i386
OBJCOPY = $(LLVM)/bin/llvm-objcopy
NM = $(LLVM)/bin/llvm-nm
CFLAGS = -ffreestanding -Os -Wall -Wextra -fno-pic -fno-pie -fno-stack-protector \
	-mno-sse -mno-sse2 -mno-mmx -mno-avx -msoft-float -fno-builtin
LDFLAGS = -T linker.ld -z norelro --image-base=0x100000

QEMU = qemu-system-i386
QEMU_FLAGS = -drive file=disk.img,format=raw,index=0,media=disk \
	-boot order=c,strict=on -net none -m 64 -no-reboot \
	-display cocoa,zoom-to-fit=on,show-cursor=off,full-grab=off,left-command-key=off

.PHONY: all run run-bg test clean

all: disk.img

boot.o: boot.s
	nasm -f elf32 boot.s -o boot.o

kernel.o: kernel.c font8x8.h
	$(CC) $(CFLAGS) -c kernel.c -o kernel.o

kernel.elf: boot.o kernel.o linker.ld
	$(LD) $(LDFLAGS) -o kernel.elf boot.o kernel.o

kernel.bin: kernel.elf
	$(OBJCOPY) -O binary kernel.elf kernel.bin
	@python3 -c "from pathlib import Path; n=Path('kernel.bin').stat().st_size; secs=(n+511)//512; \
print(f'kernel.bin={n} bytes ({secs} sectors)'); \
raise SystemExit(0 if 0 < secs <= 200 else 1)"

stage1.bin: stage1.asm kernel.elf kernel.bin
	entry=$$($(NM) kernel.elf | awk '/ _start$$/ { print $$1; exit }'); \
	secs=$$(( ($$(wc -c < kernel.bin) + 511) / 512 )); \
	echo "stage1: entry=0x$$entry sectors=$$secs"; \
	nasm -f bin \
		-DKERNEL_ENTRY=0x$$entry \
		-DKERNEL_SECTORS=$$secs \
		stage1.asm -o stage1.bin
	@test $$(wc -c < stage1.bin) -eq 512

disk.img: stage1.bin kernel.bin
	python3 pack_disk.py stage1.bin kernel.bin disk.img

# Foreground (Ctrl+C stops QEMU)
run: disk.img
	$(QEMU) $(QEMU_FLAGS)

# Detached GUI session (macOS: launch via Terminal so Cocoa can show a window)
run-bg: disk.img
	@pkill -x qemu-system-i386 2>/dev/null || true
	@sleep 0.2
	@osascript -e 'tell application "Terminal" to do script "cd \"$(CURDIR)\" && $(QEMU) $(QEMU_FLAGS); exit"' >/dev/null
	@sleep 1.2
	@pid=$$(pgrep -n -x qemu-system-i386); \
	 if [ -n "$$pid" ]; then echo $$pid > /tmp/myos-qemu.pid; echo "MyOS QEMU running (pid $$pid)"; \
	 else echo "MyOS QEMU failed to start"; exit 1; fi

test: disk.img
	python3 e2e_test.py

clean:
	rm -f *.o *.elf stage1.bin kernel.bin disk.img hdd.img floppy.img

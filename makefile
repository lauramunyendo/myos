LLVM = $(shell brew --prefix llvm)
LLD = $(shell brew --prefix lld)
CC = $(LLVM)/bin/clang -target i386-elf
LD = $(LLD)/bin/ld.lld -m elf_i386
CFLAGS = -ffreestanding -O2 -Wall -Wextra

all: kernel.bin

boot.o: boot.s
	nasm -f elf32 boot.s -o boot.o

kernel.o: kernel.c
	$(CC) $(CFLAGS) -c kernel.c -o kernel.o

kernel.bin: boot.o kernel.o linker.ld
	$(LD) -T linker.ld -o kernel.bin boot.o kernel.o

run: kernel.bin
	qemu-system-i386 -kernel kernel.bin

clean:
	rm -f *.o kernel.bin

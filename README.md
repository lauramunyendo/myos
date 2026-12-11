# MyOS

Tiny freestanding x86 OS: MBR boot, VGA Mode 13h desktop GUI, PS/2 keyboard + mouse,
Notes, Terminal, Files, Calculator, and Settings. Boots to the desktop.

## Run

Needs `nasm`, Homebrew `llvm` + `lld`, and `qemu`.

```bash
make          # build disk.img
make test     # headless end-to-end checks
make run-bg   # boot QEMU (opens Terminal so the window shows on macOS)
make run      # boot QEMU in foreground
make clean
```

## Apps

| App | Open |
|-----|------|
| Notes | **F1**, Start, taskbar, or desktop icon |
| Terminal | **F2** |
| Files | **F3** — open virtual files into Notes |
| Calculator | **F4** |
| Settings | **F5** — wallpaper themes |
| Desktop | click window **X** |

Mouse: move the **orange guest cursor** onto the target, then click. The macOS pointer is not the OS cursor (QEMU relative mouse). F1–F5 always work.

### Stuck in fullscreen? (macOS)

MyOS is launched with QEMU `full-grab=off`, so the **Command** key still reaches macOS.

| Escape | What it does |
|--------|----------------|
| **⌘⇥ (Cmd+Tab)** | Switch away from QEMU to another app |
| **⌃⌘F (Ctrl+Cmd+F)** | Exit macOS fullscreen |
| **⌘⌥Esc (Cmd+Opt+Esc)** | Force Quit → quit QEMU |
| **Ctrl+Alt+G** | Release mouse grab inside QEMU |

Prefer resizing the window with a corner instead of the green fullscreen button.

## Controls

| Input | Action |
|-------|--------|
| Start button | App menu, Reboot, Shut Down |
| Type | Edit Notes / Terminal / Calc |
| Arrows / Home / End | Move caret or selection |
| PgUp / PgDn / wheel | Scroll Notes or Terminal |
| Tab / F1–F5 | Switch apps |
| Esc | Clear Notes/Term, or leave Files/Settings |
| Taskbar clock | Live session time |

### Terminal commands

Type `help` for a vertical list. Also: `clear`, `about`/`ver`, `echo`, `uptime`,
`date`, `uname`, `whoami`, `hostname`, `free`, `ls`, `reboot`, `shutdown`,
`notes`, `files`, `calc`, `settings`.

## Layout

```
stage1.asm   MBR: LBA load kernel, Mode 13h, protected mode
boot.s       BSS clear + call kmain
kernel.c     Desktop shell + apps + input
font8x8.h    Bitmap font
linker.ld    Link at 1 MiB
pack_disk.py Build bootable disk.img
```

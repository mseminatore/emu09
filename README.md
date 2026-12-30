# EMU09 — Motorola 6809 Emulator

[![CMake CI](https://github.com/mseminatore/emu09/actions/workflows/cmake.yml/badge.svg)](https://github.com/mseminatore/emu09/actions/workflows/cmake.yml)

This project provides a Motorola 6809 CPU emulator written in C. It includes an interactive debug monitor, TRS-80 Color Computer hardware emulation, and support for Intel HEX and CoCo DECB `.bin` file formats.

## Basic Features

- **Full 6809 instruction set** — all addressing modes, ALU ops, branches, stack ops, MUL, DAA, SEX, EXG, TFR, LEA, page 2/3 prefixed opcodes, and cycle counting
- **Hitachi 6309 option** — `-6309` adds its extra registers and instructions, native mode, and the trap for illegal instructions and division by zero
- **Printer** — print to a text file from BASIC, OS-9 or any other program
- **Save states** — save the whole machine to a file and carry on later (F5 and F8)
- **Interactive debug monitor** — single-step, breakpoints, register/memory inspection, disassembly
- **File loaders** — Intel HEX (`.hex`, `.ihx`) and CoCo DECB binary (`.bin`) with auto-detection
- **CoCo 1/2 hardware emulation** — PIA (MC6821 ×2), SAM (MC6883), VDG (MC6847), keyboard matrix
- **SDL2 display window** — CoCo text/semigraphics rendering in a separate window (optional, auto-detected at build time)
- **SDL2 keyboard input** — keys stay held until released, matching real CoCo keyboard behavior
- **VDG text display fallback** — renders CoCo text screen to terminal using ANSI escape codes when SDL2 is unavailable
- **ROM support** — load Color BASIC, Extended Color BASIC, and cartridge ROMs
- **Memory-mapped UART** — simple serial I/O at `$FF00` for standalone mode
- **CPU interrupt support** — IRQ, FIRQ, NMI with proper CWAI/SYNC handling
- **Modular memory bus** — extensible device registration for hardware emulation

## Building

Requires CMake 3.16+ and a C11 compiler.

### Basic Build (no SDL2)

```bash
cmake -B build -S .
cmake --build build --config Release
```

### Build with SDL2 Display (recommended for CoCo mode)

Install SDL2 via [vcpkg](https://vcpkg.io):

```bash
vcpkg install sdl2:x64-windows     # Windows
vcpkg install sdl2                   # Linux/macOS
```

Then configure with the vcpkg toolchain:

```bash
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=<path-to-vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

CMake will auto-detect SDL2. If found, the CoCo display renders in a dedicated SDL2 window. If not found, the build falls back to ANSI terminal rendering.

The executable is produced at `build/Release/emu09.exe` (Windows) or `build/emu09` (Linux/macOS).

### Running Tests

```bash
cmake --build build --config Release --target emu09_tests
build/Release/emu09_tests    # or .\build\Release\emu09_tests.exe on Windows
```

## Usage

```
emu09 [options] [file]
```

### Options

| Option              | Description                                    |
|---------------------|------------------------------------------------|
| `-hex`              | Force Intel HEX format for input file          |
| `-bin`              | Force DECB `.bin` format for input file        |
| `-exec ADDR`        | Set execution address (hex)                    |
| `-coco`             | Enable CoCo hardware emulation mode            |
| `-roms DIR`         | Look for the BASIC ROMs in `DIR` only (implies `-coco`) |
| `-nodisk`           | Don't load Disk BASIC automatically (implies `-coco`) |
| `-basic FILE`       | Load Color BASIC ROM at `$A000` (implies `-coco`, turns off the ROM search) |
| `-extbasic FILE`    | Load Extended Color BASIC ROM at `$8000`        |
| `-rom FILE ADDR`    | Load a ROM file at the specified address        |
| `-cartridge FILE`   | Load cartridge ROM at `$C000` (implies `-coco`)  |
| `-disk FILE`        | Mount a `.DSK` floppy disk image (implies `-coco`). Repeat for drives 1-3 |
| `-cas FILE`         | Mount a `.CAS` cassette image, creating it if needed (implies `-coco`) |
| `-6309`             | Use a Hitachi 6309 CPU instead of the 6809      |
| `-lowercase`        | Show real lowercase letters (implies `-coco`; **F6** in the window) |
| `-printer FILE`     | Add printed text to the end of `FILE` (implies `-coco`) |
| `-state FILE`       | Continue from a saved state; **F5** saves to `FILE` (implies `-coco`) |
| `-monitor`          | Start in debug monitor (default: auto-run)      |
| `-h`                | Show help                                      |

### Examples

```bash
# Boot the CoCo with whatever BASIC ROMs are found (see "Finding the ROMs")
emu09

# Same, with a floppy disk image
emu09 -disk mydisk.dsk

# Load a hex file and start at its entry point
emu09 program.hex

# Boot BASIC, then load and run a machine-language program
emu09 -coco game.bin

# Load a DECB binary with a specific start address
emu09 -exec 2000 game.bin

# Boot Color BASIC
emu09 -coco -basic roms/bas11.rom

# Boot with Color BASIC and Extended BASIC
emu09 -coco -basic roms/bas11.rom -extbasic roms/extbas10.rom

# Boot a cartridge ROM (e.g. EDTASM+)
emu09 -basic roms/bas11.rom -cartridge roms/edtasm.rom

# Boot Disk Extended BASIC with a floppy disk image
emu09 -basic roms/bas11.rom -extbasic roms/extbas10.rom \
      -cartridge roms/disk11.rom -disk mydisk.dsk

# Start with no file (empty memory, enter monitor)
emu09 -monitor
```

### Finding the ROMs

With no arguments, or in CoCo mode without `-basic`, EMU09 looks for the system
ROMs by name and uses the newest version it finds:

| ROM            | File names                                         |
|----------------|----------------------------------------------------|
| Color BASIC    | `bas13.rom`, `bas12.rom`, `bas11.rom`, `bas10.rom` |
| Extended BASIC | `extbas11.rom`, `extbas10.rom`                     |
| Disk BASIC     | `disk11.rom`, `disk10.rom`                         |

It searches `./roms`, the current directory, and `roms/` beside the executable
or up to two directories above it. Use `-roms DIR` to search a different
directory instead. Files with the right name but the wrong contents are skipped
with a warning.

Disk BASIC is loaded only if Extended BASIC is, and not when `-cartridge` or
`-nodisk` is given. Giving `-basic` turns the search off, so only the ROMs you
name are loaded.

### Running Color BASIC

To boot a CoCo with Color BASIC:

```bash
emu09
```

BASIC will initialize
and display the `OK` prompt. When built with SDL2, the CoCo screen appears in a
separate window while the debug monitor stays on the terminal. Type BASIC
commands in the SDL window. Press **Ctrl+C** in the terminal to break back into
the debug monitor. Close the SDL window to stop execution.

## Monitor Commands

The debug monitor provides an interactive command line for inspecting and controlling the emulator. Press **Ctrl+C** during execution to break back into the monitor.

| Command              | Description                                      |
|----------------------|--------------------------------------------------|
| `r`                  | Display all registers and current instruction    |
| `r <reg> <val>`      | Set a register to a hex value                    |
| `d [addr] [count]`   | Disassemble instructions (default: 10 at PC)     |
| `m <addr> [len]`     | Hex dump memory (default: 64 bytes)              |
| `w <addr> <val>...`  | Write one or more bytes to memory                |
| `s`                  | Single-step one instruction                      |
| `g [addr]`           | Run (optionally from address)                    |
| `b <addr>`           | Set a breakpoint                                 |
| `bc [n]`             | Clear breakpoint `n`, or all if no argument      |
| `bl`                 | List all breakpoints                             |
| `l <file>`           | Load a file (auto-detects format)                |
| `q`                  | Quit                                             |
| `h`                  | Show help                                        |

### CoCo-Specific Commands

Available only in CoCo mode (`-coco`):

| Command | Description                          |
|---------|--------------------------------------|
| `v`     | Force VDG screen refresh             |
| `sam`   | Show SAM register state              |
| `pia`   | Show PIA0 and PIA1 register state    |
| `disk` | List the mounted disks                |
| `disk [n] <file>` | Mount a `.DSK` image in drive `n` (default 0) |
| `eject [n]` | Remove the disk from drive `n` (default 0) |
| `cas [file]` | Mount a `.CAS` image, or remove it if no file is given |
| `rewind` | Rewind the cassette tape            |
| `printer [file]` | Print to a file, or stop if no file is given |
| `save [file]` | Save the state of the machine |
| `restore [file]` | Go back to a saved state |

To change disks while a program is running, press **Ctrl+C** in the terminal,
type `disk 0 other.dsk`, then `g` to carry on. With SDL2 you can instead drop
`.dsk` or `.cas` files on the window. A dropped disk goes in drive 0; several
dropped together fill drives 0-3.

### Printing

```bash
emu09 -printer listing.txt
```

`LLIST` and `PRINT#-2` in BASIC, `/p` in OS-9, and other programs that use the
serial port then print to this file. New text is added at the end. A carriage
return becomes a new line; other printer codes are kept as they are.

Printing takes as long as on a real CoCo: 60 characters per second at BASIC's 600
baud. `POKE 150,1` changes that to 9600 baud. The emulator finds the rate by itself.
Without `-printer`, printed text is lost.

### Save States

**F5** in the SDL2 window saves everything in the machine, and **F8** goes back to
it. The title bar shows whether it worked. Without SDL2, use `save` and `restore`
in the monitor. The file is `emu09.state` in the current directory, unless you
name another:

```bash
emu09 -state daggorath.state -cartridge daggorath.ccc
```

The first time, this starts the cartridge as usual, and F5 creates the file. From
then on the same command continues where you saved; `emu09 -state daggorath.state`
is enough, because the ROMs, the cartridge and the CPU type are in the file. (It
therefore holds copies of the ROMs, so think before sharing one.)

Disks and tapes are not in the file. They are mounted again from where they were,
or from the directory of the state file. If a disk has changed since the state was
saved, it is mounted read-only: the program may still remember the old directory
and would damage the disk. Mount it again (`disk 0 file.dsk`, or drop it on the
window) to write to it anyway. Give `-disk` or `-cas` along with `-state` to use
other files. Any text still being pasted is dropped.

### Register Names

`A`, `B`, `D`, `X`, `Y`, `U`, `S`, `PC`, `DP`, `CC`, and with `-6309` also `E`, `F`, `W`, `V`, `MD`

### Example Session

```
$ emu09 test/hello.hex
Loaded 'test/hello.hex', PC=$1000
EMU09 - 6809 Emulator
Type 'h' for help

PC=1000  A=00 B=00 D=0000  X=0000 Y=0000
U=0000   S=0000  DP=00  CC=50 [.F.I....]  cycles=0
1000: LDA   #$41

emu09> s
[2 cycles] 1002: STA   $FF00
  A=41 B=00 X=0000 Y=0000 U=0000 S=0000 CC=.F.I....

emu09> d 1000 6
1000: 86 41        LDA   #$41
1002: B7 FF 00     STA   $FF00
1005: C6 42        LDB   #$42
1007: F7 FF 00     STB   $FF00
100A: 20 FE        BRA   $100A

emu09> m 1000 10
1000: 86 41 B7 FF 00 C6 42 F7 FF 00 20 FE 00 00 00 00  .A....B..... ....

emu09> q
Bye!
```

## Memory Map

### Standalone Mode

| Address       | Description                     |
|---------------|---------------------------------|
| `$0000-$FEFF` | RAM (64KB, minus I/O region)    |
| `$FF00`       | UART data (read: RX, write: TX) |
| `$FF01`       | UART status (bit 0: RX ready, bit 1: TX ready) |
| `$FFF2-$FFFF` | Interrupt vectors               |

### CoCo Mode

| Address         | Description                                   |
|-----------------|-----------------------------------------------|
| `$0000-$7FFF`   | RAM (32KB)                                    |
| `$8000-$FEFF`   | RAM (32KB) in SAM all-RAM mode, otherwise:    |
| `$8000-$9FFF`   | Extended Color BASIC ROM (8KB, optional)      |
| `$A000-$BFFF`   | Color BASIC ROM (8KB)                         |
| `$C000-$FEFF`   | ROM mirror (mirrors `$8000-$BEFF`)            |
| `$FF00-$FF03`   | PIA0 — keyboard matrix, joystick              |
| `$FF20-$FF23`   | PIA1 — sound, VDG mode, cassette              |
| `$FF40`         | DSKREG — floppy disk control latch             |
| `$FF48-$FF4B`   | WD1793 FDC — floppy disk controller registers  |
| `$FFC0-$FFDF`   | SAM — address multiplexer, video mode         |
| `$FFE0-$FFFF`   | Interrupt vectors (mirrored from ROM)         |

## CoCo Hardware Emulation

EMU09 emulates the core hardware of a TRS-80 Color Computer 1/2:

- **MC6821 PIA ×2** — Peripheral Interface Adapters with data direction registers, control registers, CA1/CB1/CA2/CB2 edge detection, IRQ generation, and CA2/CB2 output modes (manual, handshake, pulse). PIA0 handles keyboard scanning and joystick comparator; PIA1 handles VDG mode and DAC sound control.
- **MC6883 SAM** — Synchronous Address Multiplexer with set/clear bit-pair registers for video mode, display offset, memory size, CPU rate, and all-RAM mode. Double speed works as on a real machine: `POKE 65495,0` speeds up everything except RAM access, `POKE 65497,0` speeds up everything, and `POKE 65494,0` / `POKE 65496,0` undo them. Unlike real hardware, the picture stays readable and disk access keeps working. Sounds play at a higher pitch. Write-through to underlying RAM.
- **MC6847 VDG** — Video Display Generator. When built with SDL2, renders 32×16 text, semigraphics, and all 8 graphics modes (CG1-CG6, RG1-RG6) in a resizable window (256×192 native, 768×576 at first). Falls back to ANSI terminal rendering when SDL2 is unavailable.
- **Lowercase letters** — The CoCo shows lowercase as capitals in reversed colors. **F6**, or starting with `-lowercase`, shows real lowercase letters instead, as some later CoCo 2s and add-on boards for the CoCo 1 did. That is easier to read in OS-9, but programs that reverse capitals on purpose then show lowercase.
- **TV colors** (SDL2 only) — Many games draw thin black and white stripes in PMODE 4 (color set 1), which an NTSC TV shows as blue or red ("artifact colors"). The window shows these colors too. On a CoCo 1 or 2, which stripes were blue and which red could change at each power-on, so **F3** steps through blue/red, red/blue and plain black and white.
- **Keyboard Matrix** — 8×7 CoCo keyboard matrix. With SDL2, keys are tracked with press/release events for proper hold behavior. Letters, numbers, punctuation, arrow keys, ENTER, BREAK (Escape), CLEAR (Home or Tab), SHIFT, and SHIFT+0 upper/lower case (Caps Lock) are supported. In the terminal fallback, BREAK is Ctrl+B and CLEAR is Ctrl+L.
- **Pasting text** (SDL2 only) — **Ctrl+V** (Cmd+V on a Mac) types the text on the clipboard, such as a BASIC listing. The emulator runs at full speed, without sound, until it is all in. Escape stops it. Each key is held until the program has read it, so nothing is lost while BASIC stores a line.
- **Reset** (SDL2 only) — **F10** is the CoCo's Reset button: memory, and usually your BASIC program, survives. **Shift+F10** turns the machine off and on again.
- **Window size** (SDL2 only) — Drag the window to any size, or press **F4** for full screen and again to leave it. The picture keeps its shape.
- **Joysticks** (SDL2 only) — A game controller (left stick or D-pad; A, B, X or Y is fire) is the right joystick, which most single-player games read, and the mouse position over the window is the left one, with the left mouse button as fire. The controller can be plugged in at any time; only the first one is used. Without a controller, the mouse is the right joystick and the keyboard is the left one: use the numeric keypad (8/4/6/2 and diagonals, 0 or 5 is fire), or press F1 to switch the arrow keys and Alt (Option) between typing and moving the joystick. **F2** swaps the two joysticks. Connecting or disconnecting the controller goes back to the normal arrangement. Uses the CoCo's DAC+comparator successive approximation scheme with PIA0 CA2/CB2 axis multiplexer.
- **Sound** — 6-bit DAC (PIA1 Port A) and single-bit sound (PIA1 PB1) at 44.1kHz sample rate with SDL2 audio output. As on real hardware, the DAC is only heard while sound is enabled (PIA1 CB2) and the selector is on the DAC.
- **Cartridge ROM** — Load ROM packs at `$C000` via `-cartridge` flag. Program Paks start automatically through the CART interrupt (PIA1 CB1 → FIRQ), as on real hardware. Disk BASIC is started by Extended BASIC, which looks for its `DK` signature. Standard 8K and 16K ROM packs are supported (e.g. EDTASM+, game cartridges), and larger ones up to 512K that choose the 16K at `$C000` by writing its number to `$FF40`. The disk controller uses the same address, so it is not available with those.
- **WD1793 Floppy Disk Controller** — Emulates the CoCo disk controller at `$FF40-$FF4B`. Supports Restore, Seek, Step, Read Sector and Write Sector (single or multiple), Read Address, Read Track, Write Track (format), and Force Interrupt commands. Read Track recreates the gaps, sector IDs and CRCs that the image does not store. DRQ halts the CPU for data transfer (matching Disk BASIC's I/O model). INTRQ triggers NMI on command completion. Backed by `.DSK` files in JVC format: 256-byte sectors, up to 80 tracks of 18 sectors, one or two sides, with or without a JVC header. Without a header an image is taken as single-sided, unless it is too large for that or is an OS-9 disk that says otherwise. Use with Disk Extended BASIC ROM as a cartridge. Create/manage `.DSK` files with [dsktools](https://github.com/mseminatore/dsktools).
- **ROM Mirroring** — `$C000-$FEFF` mirrors `$8000-$BEFF`; `$FFE0-$FFFF` mirrors `$BFE0-$BFFF` (interrupt vectors from ROM). Cartridge ROM overrides the mirror at `$C000`.
- **CPU Interrupts** — PIA0 generates IRQ (vsync at 60Hz, and horizontal sync on every line when a program enables it); PIA1 generates FIRQ. CWAI and SYNC are fully supported with proper register save behavior.

### Cassette tapes

`emu09 -cas mytape.cas` mounts a tape for `CSAVE`, `CLOAD`, `CSAVEM`, `CLOADM`
and tape data files. Saves are always added at the end of the tape, so earlier
programs are kept. After a save, the tape is positioned at the file just saved,
so a plain `CLOAD` loads it back. When a load reaches the end of the tape it
gives `?IO ERROR` and rewinds; repeat the command to search from the start. The
monitor's `rewind` command does the same at any time.

BASIC's own tape commands are intercepted and run instantly. Programs with their
own tape routines use the tape hardware instead: the emulator turns the file into
the tape signal and records the signal they put out. That runs at the speed of a
real tape, about 1500 bits per second.

## File Formats

### Intel HEX

Standard Intel HEX format with support for record types:
- `00` — Data
- `01` — End of File
- `02` — Extended Segment Address
- `03` — Start Segment Address (sets entry point)
- `04` — Extended Linear Address

### CoCo DECB `.bin`

Tandy Color Computer DECB binary format:
- **Preamble blocks** (`$00`): 2-byte length + 2-byte load address + data
- **Postamble** (`$FF`): 2 zero bytes + 2-byte execution address

## OS-9

OS-9 Level One and other disks that start with the `DOS` command work. That command needs Disk BASIC 1.1 (`disk11.rom`). With Disk BASIC 1.0, put the disk in drive 0 and paste this program instead. It loads track 34 at `$2600` and starts it, as `DOS` does:

```basic
10 FOR I=0 TO 46:READ A:POKE 3584+I,A:NEXT:EXEC 3584
20 DATA 190,192,6,134,2,167,132,111,1,134,34,167,2,134,1,167
30 DATA 3,204,38,0,237,4,173,159,192,4,190,192,6,109,6,38
40 DATA 13,108,4,108,3,166,3,129,19,38,235,126,38,2,57
RUN
```

OS-9 writes to its disks, so use a copy.

Add `-lowercase` to see real lowercase letters. To see only capitals instead, type
`tmode upc=1` in NitrOS-9. It starts with caps lock on; CLEAR+0 (**Tab**
or **Home** with **0**) turns that off, so that you can type lowercase.

NitrOS-9 comes in versions for the 6809 and the 6309. The 6309 disks need `-6309`; without it they stop during startup:

```bash
emu09 -6309 -disk nitros9-6309-disk1.dsk -disk nitros9-6309-disk2.dsk
```

`cputype` then reports a 6309 in native mode. Use the CoCo 1/2 (Level 1) disks: Level 2 needs a CoCo 3.

## Known Limitations

- **Cassette** — `.CAS` files store bits, not the original signal, so only programs that use the standard 1200/2400 Hz tape format can load and save.
- **Semigraphics modes** — The SDL2 window shows SG4, SG6, SG8, SG12 and SG24; the terminal display shows SG4 only.

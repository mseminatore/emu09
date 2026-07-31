# EMU09 — Motorola 6809 Emulator

[![CMake on a single platform](https://github.com/mseminatore/emu09/actions/workflows/cmake.yml/badge.svg)](https://github.com/mseminatore/emu09/actions/workflows/cmake.yml)

This project provides a Motorola 6809 CPU emulator written in C. It includes an interactive debug monitor, TRS-80 Color Computer hardware emulation, and support for Intel HEX and CoCo DECB `.bin` file formats.

## Basic Features

- **Full 6809 instruction set** — all addressing modes, ALU ops, branches, stack ops, MUL, DAA, SEX, EXG, TFR, LEA, page 2/3 prefixed opcodes, and cycle counting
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
| `-basic FILE`       | Load Color BASIC ROM at `$A000` (implies `-coco`) |
| `-extbasic FILE`    | Load Extended Color BASIC ROM at `$8000`        |
| `-rom FILE ADDR`    | Load a ROM file at the specified address        |
| `-cartridge FILE`   | Load cartridge ROM at `$C000` (implies `-coco`)  |
| `-disk FILE`        | Mount a `.DSK` floppy disk image (implies `-coco`) |
| `-monitor`          | Start in debug monitor (default: auto-run)      |
| `-h`                | Show help                                      |

### Examples

```bash
# Load a hex file and start at its entry point
emu09 program.hex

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
emu09
```

### Running Color BASIC

To boot a CoCo with Color BASIC:

```bash
emu09 -coco -basic roms/bas11.rom -extbasic roms/extbas10.rom
```

Then type `g` at the monitor prompt to start execution. BASIC will initialize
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
| `m <addr> <val>`     | Write a byte to memory                           |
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

### Register Names

`A`, `B`, `D`, `X`, `Y`, `U`, `S`, `PC`, `DP`, `CC`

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
- **MC6883 SAM** — Synchronous Address Multiplexer with set/clear bit-pair registers for video mode, display offset, memory size, CPU rate, and all-RAM mode. Write-through to underlying RAM.
- **MC6847 VDG** — Video Display Generator. When built with SDL2, renders 32×16 text, SG4 semigraphics, and all 8 graphics modes (CG1-CG6, RG1-RG6) in a dedicated 768×576 pixel window (256×192 native, 3× scaled). Falls back to ANSI terminal rendering when SDL2 is unavailable.
- **Keyboard Matrix** — 8×7 CoCo keyboard matrix. With SDL2, keys are tracked with press/release events for proper hold behavior. Letters, numbers, punctuation, arrow keys, ENTER, BREAK (Escape), and SHIFT are supported.
- **Joystick** — Right joystick emulated via mouse position over the SDL window (0–63 range). Uses the CoCo's DAC+comparator successive approximation scheme with PIA0 CA2/CB2 axis multiplexer.
- **Sound** — 6-bit DAC via PIA1 Port A at 44.1kHz sample rate with SDL2 audio output.
- **Cartridge ROM** — Load ROM packs at `$C000` via `-cartridge` flag. BASIC auto-detects cartridges by checking for a `JMP` instruction (`$7E`) at `$C000` and jumps to the cartridge entry point on boot. Standard 8K and 16K ROM packs are supported (e.g. EDTASM+, game cartridges).
- **WD1793 Floppy Disk Controller** — Emulates the CoCo disk controller at `$FF40-$FF4B`. Supports Restore, Seek, Read Sector, Write Sector, and Force Interrupt commands. DRQ halts the CPU for data transfer (matching Disk BASIC's I/O model). INTRQ triggers NMI on command completion. Backed by `.DSK` files in JVC format (raw sectors, 35 tracks × 18 sectors × 256 bytes). Use with Disk Extended BASIC ROM as a cartridge. Create/manage `.DSK` files with [dsktools](https://github.com/mseminatore/dsktools).
- **ROM Mirroring** — `$C000-$FEFF` mirrors `$8000-$BEFF`; `$FFE0-$FFFF` mirrors `$BFE0-$BFFF` (interrupt vectors from ROM). Cartridge ROM overrides the mirror at `$C000`.
- **CPU Interrupts** — PIA0 generates IRQ (vsync at 60Hz); PIA1 generates FIRQ. CWAI and SYNC are fully supported with proper register save behavior.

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

## Architecture

```
src/
├── main.c            CLI entry point, argument parsing
├── cpu.h / cpu.c     6809 CPU core with interrupt support
├── bus.h / bus.c     Memory bus with device registration and ROM protection
├── coco.h / coco.c   CoCo machine integration (device wiring, ROM mirroring)
├── monitor.h / .c    Interactive debug monitor
├── loader.h / .c     Intel HEX and DECB file loaders
├── disasm.h / .c     6809 disassembler
└── devices/
    ├── uart.h / .c   Memory-mapped UART device
    ├── pia.h / .c    MC6821 PIA (generic, instantiated twice)
    ├── sam.h / .c    MC6883 SAM address multiplexer
    ├── vdg.h / .c    MC6847 VDG with ANSI terminal rendering (fallback)
    ├── sdl_display.h/.c  SDL2 display backend (optional, auto-detected)
    ├── sound.h / .c  SDL2 audio output (6-bit DAC, 44.1kHz)
    ├── keyboard.h/.c CoCo keyboard matrix
    └── fdc.h / .c    WD1793 floppy disk controller + DSKREG latch

test/
├── testy/            Test framework (vendored from github.com/mseminatore/testy)
├── test_all.c        Test runner
├── test_cpu.c        CPU instruction and interrupt tests
├── test_bus.c        Bus, device dispatch, and ROM tests
├── test_pia.c        PIA register and IRQ tests
├── test_sam.c        SAM bit-pair register tests
├── test_loader.c     Loader format tests
└── test_fdc.c        FDC register, seek, and sector R/W tests
```

The memory bus uses a modular device registration system. Devices register an address range and read/write callbacks via `bus_register_device()`. In CoCo mode, the PIA, SAM, and VDG devices are registered; in standalone mode, a simple UART is used instead.

## Known Limitations

- **No cassette I/O** — `CLOAD`/`CSAVE` commands are not functional.
- **Left joystick** — Only the right joystick is mapped (to mouse position). Left joystick stays at center.
- **Semigraphics modes** — Only SG4 is implemented. SG6/SG8/SG12/SG24 require the VDG EXT pin, which is not wired on stock CoCo 1/2 hardware.

## License

See [LICENSE](LICENSE) for details.

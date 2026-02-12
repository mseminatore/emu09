# EMU09 — Motorola 6809 Emulator

A Motorola 6809 CPU emulator written in C with an interactive debug monitor, supporting Intel HEX and CoCo DECB `.bin` file formats.

## Features

- **Full 6809 instruction set** — all addressing modes, ALU ops, branches, stack ops, MUL, DAA, SEX, EXG, TFR, LEA, page 2/3 prefixed opcodes, and cycle counting
- **Interactive debug monitor** — single-step, breakpoints, register/memory inspection, disassembly
- **File loaders** — Intel HEX (`.hex`, `.ihx`) and CoCo DECB binary (`.bin`) with auto-detection
- **Memory-mapped UART** — simple serial I/O at `$FF00` for text output/input
- **Modular memory bus** — extensible device registration for future hardware emulation (e.g., CoCo PIAs, VDG, SAM)

## Building

Requires CMake 3.16+ and a C11 compiler.

```bash
cmake -B build -S .
cmake --build build --config Release
```

The executable is produced at `build/Release/emu09.exe` (Windows) or `build/emu09` (Linux/macOS).

## Usage

```
emu09 [options] [file]
```

### Options

| Option        | Description                            |
|---------------|----------------------------------------|
| `-hex`        | Force Intel HEX format for input file  |
| `-bin`        | Force DECB `.bin` format for input file|
| `-exec ADDR`  | Set execution address (hex)            |
| `-h`          | Show help                              |

### Examples

```bash
# Load a hex file and start at its entry point
emu09 program.hex

# Load a DECB binary with a specific start address
emu09 -exec 2000 game.bin

# Start with no file (empty memory, enter monitor)
emu09
```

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

emu09> r pc 1000
PC = $1000

emu09> q
Bye!
```

## Memory Map

| Address       | Description                     |
|---------------|---------------------------------|
| `$0000-$FEFF` | RAM (64KB, minus I/O region)    |
| `$FF00`       | UART data (read: RX, write: TX) |
| `$FF01`       | UART status (bit 0: RX ready, bit 1: TX ready) |
| `$FFF2-$FFFF` | Interrupt vectors (NMI, SWI, IRQ, FIRQ, RESET) |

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
├── cpu.h / cpu.c     6809 CPU core (fetch/decode/execute)
├── bus.h / bus.c     Memory bus with device registration
├── monitor.h / .c    Interactive debug monitor
├── loader.h / .c     Intel HEX and DECB file loaders
├── disasm.h / .c     6809 disassembler
└── devices/
    └── uart.h / .c   Memory-mapped UART device
```

The memory bus uses a modular device registration system. Devices register an address range and read/write callbacks via `bus_register_device()`, making it straightforward to add new hardware (PIAs, VDG, SAM, etc.) in the future.

## License

See [LICENSE](LICENSE) for details.
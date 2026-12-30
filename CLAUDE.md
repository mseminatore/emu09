# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

EMU09 is a Motorola 6809 CPU emulator written in C11, with an interactive debug monitor and TRS-80 Color Computer (CoCo 1/2) hardware emulation. It supports Intel HEX and CoCo DECB `.bin` file loading.

## Build

```bash
cmake -B build -S .
cmake --build build --config Release
```

SDL2 (via vcpkg or system package) is auto-detected: if found, the build defines `EMU09_SDL`, compiles `src/devices/sdl_display.c`, and renders the CoCo display/audio in a real window; if not found, it falls back to ANSI terminal rendering with no audio. To force an SDL2 build with vcpkg:

```bash
cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=<path-to-vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

The executable lands at `build/emu09` (Linux/macOS) or `build/Release/emu09.exe` (Windows).

## Tests

There is a single test binary (`emu09_tests`) built from the same core sources as `emu09` plus `test/*.c`, using a small vendored framework (`test/testy`). It has no filtering flag — running it always runs every module.

```bash
cmake --build build --config Release --target emu09_tests
build/emu09_tests          # or ctest --test-dir build
```

To add a test module: add `void test_<name>_main(void)` in a new `test/test_<name>.c`, forward-declare and call it from `test/test_all.c`, and add the file to both `EMU09_CORE_SOURCES`-adjacent test lists in `CMakeLists.txt` (the `add_executable(emu09_tests ...)` source list).

## Running the emulator

```bash
emu09                                                 # boot CoCo if ROMs are found in ./roms etc.
emu09 -disk mydisk.dsk                                # same, with a floppy image
emu09 program.hex                                    # load hex, run from entry point
emu09 -exec 2000 game.bin                             # DECB binary, explicit start addr
emu09 -coco -basic roms/bas11.rom -extbasic roms/extbas10.rom   # boot Color BASIC
emu09 -basic roms/bas11.rom -extbasic roms/extbas10.rom \
      -cartridge roms/disk11.rom -disk mydisk.dsk     # Disk BASIC + floppy image
emu09 -monitor                                        # start in the debug monitor
emu09 -6309 -disk nitros9.dsk                         # Hitachi 6309 CPU instead of the 6809
```

`-basic`, `-extbasic`, `-cartridge`, `-disk`, `-cas`, `-roms`, `-nodisk`, `-lowercase`, `-printer`, and `-state` all imply `-coco` mode. Without `-basic`, `romfind.c` finds the system ROMs by conventional name and checks their contents. ROMs are not checked into the repo (`.gitignore`d) — see README for where to source `bas11.rom`/`extbas10.rom`. `.DSK` images are created/managed with the companion [dsktools](https://github.com/mseminatore/dsktools) project.

Once running, type `h` at the `emu09>` monitor prompt for the command list (`s` step, `g` go, `b`/`bc`/`bl` breakpoints, `d` disassemble, `m` memory, `r` registers; `w` write; CoCo mode adds `v`/`sam`/`pia`/`disk`/`eject`/`cas`/`rewind`). Ctrl+C during execution breaks back into the monitor.

## Architecture

```
src/
├── main.c            CLI entry point, argument parsing
├── cpu.h / cpu.c     6809 CPU core: all addressing modes, ALU ops, interrupts (IRQ/FIRQ/NMI), CWAI/SYNC; Hitachi 6309 when `cpu.is_6309` is set
├── bus.h / bus.c     Memory bus: device registration, ROM regions/protection, RAM address folding
├── coco.h / coco.c   CoCo machine integration — wires PIA/SAM/VDG/keyboard/FDC onto the bus, ROM mirroring, tick loop
├── state.h / .c      Save states (F5/F8, `-state`, `save`/`restore`)
├── monitor.h / .c    Interactive debug monitor (step, breakpoints, register/memory inspection)
├── romfind.h / .c    Finds Color/Extended/Disk BASIC ROMs by conventional name
├── throttle.h / .c   Paces frames in real time (all builds)
├── loader.h / .c     Intel HEX and DECB .bin file loaders (auto-detected by extension/content)
├── disasm.h / .c     6809/6309 disassembler
└── devices/
    ├── uart.h/.c        Memory-mapped UART, standalone (non-CoCo) mode only
    ├── pia.h/.c         MC6821 PIA — generic, instantiated twice (PIA0: keyboard/joystick/vsync and hsync IRQ; PIA1: sound/VDG mode/FIRQ)
    ├── sam.h/.c         MC6883 SAM address multiplexer (set/clear bit-pair registers; selects the RAM page in `bus_t.ram_page`)
    ├── vdg.h/.c         MC6847 VDG, ANSI terminal rendering fallback
    ├── sdl_display.h/.c SDL2 display backend (text/SG4/CG1-6/RG1-6), built only when EMU09_SDL is defined
    ├── sound.h/.c       SDL2 audio output (44.1kHz); stubs without EMU09_SDL. Sources are mixed in `update_sound()` (`coco.c`)
    ├── keyboard.h/.c    CoCo 8x7 keyboard matrix
    ├── cassette.h/.c    .CAS tape image: whole blocks for the ROM traps, or as a tape signal
    ├── printer.h/.c     Serial port output to a file; works out characters and baud rate from the signal
    └── fdc.h/.c         WD1793 floppy disk controller + DSKREG latch, JVC-format .DSK backing store (`read_layout()` works out sides, tracks and header)

test/
├── testy/            Vendored test framework (github.com/mseminatore/testy)
├── test_all.c        Registers every test module — add new modules here
└── test_<x>.c        Per-module tests (cpu, 6309, bus, pia, sam, loader, fdc, romfind, cassette, coco, keyboard, throttle, disasm, sound, state, printer)
```

Devices attach to the bus via `bus_register_device(bus, start, end, ctx, read_fn, write_fn)` (`src/bus.h`) — an address-range + context pointer + read/write callback pair, dispatched by `bus_read8`/`bus_write8`. In CoCo mode `coco.c` registers PIA0, PIA1, SAM, keyboard, and FDC this way; in standalone mode only the UART is registered. ROM regions are tracked separately (`bus_load_rom`/`bus_is_rom`) and are write-protected. In CoCo mode the ROM at `$8000-$BFFF` lives in `coco_t.sys_rom`, apart from the RAM under it, so SAM all-RAM mode works; `$C000-$FEFF` mirrors `$8000-$BEFF` and `$FFE0-$FFFF` mirrors `$BFE0-$BFFF`, with cartridge ROM overriding the `$C000` mirror.

The CPU core (`cpu.c`) is machine-agnostic and only depends on the bus interface — it has no knowledge of CoCo-specific devices. Machine time is `coco_t.half_cycles`, advanced by `coco_step()` according to the SAM speed setting; use it, not `cpu->cycles`, for anything timed. `coco.c` is the integration point that ticks devices each cycle and routes PIA0/PIA1 interrupt lines to IRQ/FIRQ.

The 6309 (`-6309`) shares the 6809 code: `execute_6309()` handles the opcodes that differ and passes the rest to `execute_6809()`. `cpu_init()` clears `is_6309`, so set it afterwards. TFM copies one byte per `cpu_step()` and leaves PC on the instruction (`cpu->repeating`), so interrupts can come in between. Where documents disagree, flags and timing follow measurements on real chips; the comments in `cpu.c` say which.

Save states (`state.c`): `io_machine()` lists every saved field once, for both saving and loading. A new field in the machine's state must be added there, with a range check if it is an index or a count, and `STATE_VERSION` raised. Loading fills in a copy and only then replaces the machine.

`$FF40` belongs to whatever is in the cartridge slot (`slot_write`, `coco.c`): the bank number of a cartridge over 16K, otherwise the disk controller's DSKREG.

The FDC transfers data as soon as a command is given, with no rotation delay. A program may still change the drive or side in DSKREG before it takes the first byte (`fdc_drive_changed`, `fdc.c`); NitrOS-9's boot loader does.

Two known correctness traps documented in `BUILDING_A_COCO_EMULATOR.md`: a macro double-evaluation bug in a CPU register-set macro, and subtle PIA CA2/CB2 edge-detection semantics — read that file before touching interrupt or PIA edge-detect logic.

## Known limitations

- BASIC tape commands are trapped (`coco_cassette_trap`). Other software gets a tape signal made from the `.CAS` bits (`cassette_read_signal`/`cassette_write_signal`, timed in CPU cycles); only the standard 1200/2400 Hz format works.
- Joysticks need SDL: one is the mouse, the other the first game controller or keys (`sdl_display_get_joysticks`). The mouse is the right one, unless a controller is connected; F2 swaps them.
- SDL video is drawn line by line in `update_video()` (`coco.c`), so mid-frame mode changes show; the ANSI terminal display is drawn once per frame.
- Pasted text is typed by `paste_tick` (`keyboard.c`), which waits for the program to scan each key; `coco_tick` drops the throttle and sound meanwhile.
- NTSC artifact colors are shown for RG6 with CSS=1 only (`draw_artifact_line`, SDL); F3 changes them.
- Lowercase (F6, `-lowercase`) is a display setting, like F3: not part of a saved state. It changes codes `$00-$1F` everywhere, as an add-on board did.
- SG6 is text mode with GM0 set (wired to the VDG INT/EXT line). SG8/12/24 come from text mode with a shorter SAM row (`sam_video_next_line`).

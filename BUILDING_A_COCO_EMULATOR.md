# Building a TRS-80 Color Computer Emulator: Lessons Learned

This document captures the key technical challenges and solutions encountered while building **emu09**, a Motorola 6809 CPU emulator with TRS-80 Color Computer (CoCo 1/2) hardware emulation. If you're building your own CoCo emulator — or any retro system emulator — these notes should save you significant debugging time.

## Project Overview

The emulator started as a bare 6809 CPU core with a debug monitor, then progressively added CoCo hardware: PIA, SAM, VDG, keyboard, graphics modes, and sound. It uses SDL2 for display and audio output, with a fallback ANSI terminal renderer when SDL2 is unavailable.

### Architecture

```
src/
├── main.c              CLI entry, argument parsing, CoCo mode setup
├── cpu.h / cpu.c       6809 CPU core (all instructions, interrupts)
├── bus.h / bus.c       Memory bus with device registration, ROM protection
├── coco.h / coco.c     CoCo machine integration (PIA/SAM/VDG wiring, ROM mirrors, tick loop)
├── monitor.h / .c      Interactive debug monitor (step, breakpoints, disassembly)
├── loader.h / .c       Intel HEX and DECB .bin file loaders
├── disasm.h / .c       6809 disassembler
└── devices/
    ├── pia.h / .c      MC6821 PIA (generic, instantiated ×2)
    ├── sam.h / .c      MC6883 SAM address multiplexer
    ├── vdg.h / .c      MC6847 VDG (ANSI terminal fallback)
    ├── sdl_display.h/.c  SDL2 display (text, semigraphics, all graphics modes)
    ├── keyboard.h / .c CoCo keyboard matrix with SDL key events
    ├── sound.h / .c    SDL2 audio output (6-bit DAC, ring buffer)
    └── uart.h / .c     Simple serial I/O for standalone (non-CoCo) mode
```

---

## The CoCo Hardware You Need to Emulate

### Memory Map

| Address         | Description                                   |
|-----------------|-----------------------------------------------|
| `$0000-$7FFF`   | RAM (32KB)                                    |
| `$8000-$9FFF`   | Extended Color BASIC ROM (8KB, optional)      |
| `$A000-$BFFF`   | Color BASIC ROM (8KB)                         |
| `$C000-$FEFF`   | ROM mirror (mirrors `$8000-$BEFF`)            |
| `$FF00-$FF03`   | PIA0 — keyboard matrix, vsync interrupt       |
| `$FF20-$FF23`   | PIA1 — DAC (sound), VDG mode, cassette        |
| `$FFC0-$FFDF`   | SAM — address multiplexer, video mode         |
| `$FFE0-$FFFF`   | Interrupt vectors (mirrored from ROM)         |

### Key Devices

- **MC6821 PIA ×2** — Peripheral Interface Adapters with bidirectional ports, data direction registers, control registers, and interrupt generation
- **MC6883 SAM** — Synchronous Address Multiplexer, uses set/clear bit-pair registers
- **MC6847 VDG** — Video Display Generator, multiple text and graphics modes
- **Keyboard** — 8×7 matrix scanned through PIA0

---

## Critical Bugs and Gotchas

### 1. C Macro Double-Evaluation Bug (CPU_SET_D)

**Symptom:** Programs crash when the screen scrolls. The `LDD n,X` instruction produces correct results for the A register but garbage for B.

**Root cause:** The `CPU_SET_D` macro evaluated its argument twice:

```c
// WRONG — evaluates val twice
#define CPU_SET_D(cpu, val) do { \
    (cpu)->a = (uint8_t)((val) >> 8); \
    (cpu)->b = (uint8_t)((val) & 0xFF); \
} while(0)
```

When `val` is `op_ld16(cpu, fetch16(cpu))`, `fetch16()` advances the program counter. The first evaluation fetches the operand correctly, but the second evaluation reads the *next* instruction's bytes as the operand, corrupting register B.

**Fix:** Use a local variable to evaluate `val` exactly once:

```c
#define CPU_SET_D(cpu, val) do { \
    uint16_t _d = (val); \
    (cpu)->a = (uint8_t)(_d >> 8); \
    (cpu)->b = (uint8_t)(_d & 0xFF); \
} while(0)
```

**Lesson:** Audit every macro that evaluates its argument more than once. If any argument has side effects (advancing PC, modifying state), this class of bug will manifest as bizarre, hard-to-trace corruption.

---

### 2. VDG Field Sync (Vsync) Wired to Wrong PIA Pin

**Symptom:** BASIC's `SOUND` command hangs forever. The timer at `$0112` never decrements, so SOUND waits indefinitely.

**Root cause:** The VDG's Field Sync (FS) output goes to **PIA0 CB1**, not PIA1 CB1. Many documents casually say "vsync triggers FIRQ" which is misleading — it actually triggers PIA0's IRQ output, which connects to the CPU's **IRQ** line (not FIRQ).

```
Correct wiring:   VDG FS → PIA0 CB1 → PIA0 IRQ output → CPU IRQ pin
Wrong wiring:     VDG FS → PIA1 CB1 → PIA1 IRQ output → CPU FIRQ pin
```

**How to verify:** After BASIC boots, examine PIA register values:
- PIA0 CRB = `$35` → bit 0 = 1 → **CB1 interrupt enabled** ✓
- PIA1 CRB = `$B4` → bit 0 = 0 → CB1 interrupt disabled ✗

BASIC only enables interrupts on PIA0 CB1. If your vsync fires PIA1, BASIC never sees it.

**Fix:**
```c
// In your vsync/frame boundary code:
pia_set_cb1(&coco->pia0, true);   // NOT pia1!
pia_set_cb1(&coco->pia0, false);
```

---

### 3. The 6-Bit DAC Is on PIA1 Port A, Not Port B

**Symptom:** `SOUND` command completes (after fixing #2) but produces no audible output. DAC value never changes from 0.

**Root cause:** The CoCo's 6-bit DAC is connected to **PIA1 Port A** (`$FF20`), bits 7-2. Port B (`$FF22`) controls VDG mode bits. Many descriptions say "PIA1 controls sound" without specifying *which port*.

```
$FF20 = PIA1 Port A data register → 6-bit DAC (sound output)
$FF22 = PIA1 Port B data register → VDG mode control (AG, CSS, GM0-2)
```

**Fix:** Extract the DAC value in your PIA1 Port A write handler:
```c
void pia1_write_port_a(uint8_t data) {
    uint8_t dac6 = (data >> 2) & 0x3F;  // 6-bit DAC from bits 7-2
    sound_update_dac(dac6);
}
```

---

### 4. VDG Mode Bit Mapping (PIA1 Port B → VDG Pins)

**Symptom:** Graphics modes display incorrectly — wrong colors, wrong resolution, or black screen. Switching from graphics back to text shows garbage.

**Root cause:** The mode lines are easy to wire in the wrong order. The pin connections are:

| PIA1 PB Bit | VDG Pin | Function           |
|-------------|---------|-------------------|
| PB3         | CSS     | Color Set Select  |
| PB4         | GM0     | Graphics Mode 0   |
| PB5         | GM1     | Graphics Mode 1   |
| PB6         | GM2     | Graphics Mode 2   |
| PB7         | A/G     | Alpha/Graphics    |

**Beware of testing with `PMODE 4:SCREEN 1,1` only.** It writes `$F8`, all five bits set, which looks right in any order. `SCREEN 1,0` writes `$F0`, `PMODE 3:SCREEN 1,0` writes `$E0`, and `SCREEN 0,1` writes `$08`; those show whether the order is correct.

```c
uint8_t ag  = (pb >> 7) & 0x01;
uint8_t gm  = (pb >> 4) & 0x07;
uint8_t css = (pb >> 3) & 0x01;
```

CSS does not affect semigraphics-4 colors.

---

### 5. Do Not Filter `$FF` Writes to `$FF22`

An earlier version of this emulator ignored writes of `$FF` to PIA1 Port B, believing that BASIC's idle loop made them. BASIC's keyboard scan writes to PIA0 Port B (`$FF02`), not `$FF22`. Programs do write `$FF` to `$FF22` to select RG6 with color set 1, so latch every write.

---

### 6. Signal Handler Re-registration on Windows

**Symptom:** First Ctrl+C breaks into the debug monitor. Second Ctrl+C kills the process.

**Root cause:** On Windows, `signal()` has one-shot semantics — the handler reverts to `SIG_DFL` after the first invocation.

**Fix:** Re-register the handler inside itself:
```c
void signal_handler(int sig) {
    signal(SIGINT, signal_handler);  // re-arm on Windows
    running = false;
}
```

---

### 7. BASIC ROM Initialization Must Complete Before Running Programs

**Symptom:** Loading a `.bin` file and jumping to its entry point crashes or produces bizarre behavior, even though the ROM is loaded.

**Root cause:** Color BASIC's boot code initializes critical RAM locations: interrupt vectors at `$0100-$010F`, keyboard tables at `$0152+`, system variables, PIA configuration, etc. If you set PC directly to the program's entry point, none of this initialization happens. Programs that call ROM routines (e.g., POLCAT for keyboard input via `JSR [$A000]`) will crash because the RAM vectors point to uninitialized memory.

**Fix:** In CoCo mode, always let BASIC boot first (PC starts at reset vector `$A027`). Defer `.bin` loading until after BASIC has initialized. When loading a program:
1. Load the binary data into RAM
2. Poke BASIC's memory protection variables to reserve the program's memory:
   - MEMSIZ (`$0027-$0028`) — top of BASIC's usable RAM
   - STRTAB (`$0023-$0024`) — string space top  
   - FRETOP (`$0021-$0022`) — free space top
3. The user types `EXEC &Haddr` to start the program (equivalent to `CLEAR 200,&Haddr` + `EXEC`)

### 8. Signed Branches: Compare N and V as Booleans

BGE, BLT, BGT and BLE depend on N xor V. The two flags are different bits of CC, so `(cc & N) ^ (cc & V)` is non-zero when both are set, and the branch goes the wrong way. It only shows after a signed overflow with a negative result, so most programs run fine.

**Fix:** `bool less = !(cc & CC_N) != !(cc & CC_V);` and test all 16 combinations of N, Z, V and C.

### 9. Disk Side Selected After the Command

NitrOS-9's boot loader gives the Read Sector command first and selects the side afterwards. On a real drive the sector takes milliseconds to arrive, so this works. An emulator that latches the side with the command and has the data ready at once reads the wrong side.

**Fix:** if the drive or side changes before the first byte is taken, start the command again.

---

## VDG Graphics Modes Reference

The MC6847 VDG supports 8 graphics modes, selected by the AG bit and 3 GM bits:

| GM Value | AG=0 (Semigraphics) | AG=1 (Graphics)         |
|----------|---------------------|-------------------------|
| 0        | SG4 (text mode)     | CG1: 64×64, 4-color     |
| 1        | SG6                 | RG1: 128×64, 2-color    |
| 2        | SG8                 | CG2: 128×64, 4-color    |
| 3        | SG12                | RG2: 128×96, 2-color    |
| 4        | SG24                | CG3: 128×96, 4-color    |
| 5        | (unused)            | RG3: 128×192, 2-color   |
| 6        | (unused)            | CG6: 128×192, 4-color   |
| 7        | (unused)            | RG6: 256×192, 2-color   |

**CG modes** (color graphics): 4 colors per pixel, 2 bits per pixel. Two color sets selected by CSS:
- CSS=0: Green, Yellow, Blue, Red
- CSS=1: Buff, Cyan, Magenta, Orange

**RG modes** (resolution graphics): 2 colors per pixel, 1 bit per pixel:
- CSS=0: Black/Green
- CSS=1: Black/Buff

**Artifact colors:** RG6 pixels are finer than NTSC color can follow, so on a TV the bit patterns `01 01...` and `10 10...` in black/buff show as solid blue and red. Many games, such as Mega-Bug, rely on it and look like black and white stripes without it. Which pattern is which color depended on how the CoCo powered up, so let the user swap them.

All graphics modes read from the display buffer starting at the SAM's configured display offset (default `$0400`).

---

## Sound Implementation

### CoCo Sound Hardware

The CoCo has a simple 6-bit DAC formed by PIA1 Port A bits 7-2 at address `$FF20`. BASIC's `SOUND` command generates a square wave by rapidly toggling the DAC value. A 60Hz timer (driven by the VDG vsync interrupt) controls tone duration.

### Emulation Approach

1. **DAC update** — On every write to PIA1 Port A, extract the 6-bit DAC value and store it as the current sample level (no audio processing here — keep it lightweight):
   ```c
   int16_t sample = (int16_t)((int)dac6 * 1024 - 32768);
   ```

2. **Sample generation** — In the main tick loop, convert elapsed CPU cycles to audio samples at 44.1kHz. Use a fixed-point accumulator (24.8 format) to track fractional cycles:
   ```
   CPU cycles per sample = 895000 / 44100 ≈ 20.29
   ```

3. **Ring buffer** — Write generated samples to a ring buffer. An SDL audio callback pulls samples from the buffer for playback.

4. **Frame-rate throttle** — At each vsync boundary, use `SDL_Delay` to maintain real-time 60fps. This keeps audio output in sync with actual time.

**Key design decisions:**
- Don't call `SDL_LockAudioDevice` on every DAC write — the overhead destroys performance
- Use a non-blocking flush: if the buffer is nearly full, skip rather than block
- Cap the cycle accumulator to prevent runaway sample generation after pauses

---

## Interrupt Wiring

Getting interrupts right is critical for anything beyond simple programs:

```
PIA0 IRQ output → CPU IRQ pin
PIA1 IRQ output → CPU FIRQ pin

VDG FS (vsync) → PIA0 CB1 → triggers PIA0 IRQ → CPU IRQ
VDG HS (hsync) → PIA0 CA1 → same IRQ, every 57 CPU cycles; BASIC leaves it disabled
```

BASIC's IRQ handler (vectored through `$FFF8` → RAM at `$010C`) services the 60Hz timer. It:
1. Reads PIA0 data register to clear the interrupt flag
2. Decrements the timer at `$0112` (used by `SOUND` duration)
3. Updates the cursor blink counter

If the vsync interrupt doesn't fire, or fires on the wrong PIA, BASIC's timer never counts down and `SOUND` hangs.

---

## ROM Mirroring

The CoCo mirrors ROM into multiple address ranges:

- `$C000-$FEFF` mirrors `$8000-$BEFF` (ROM appears twice in upper memory)
- `$FFE0-$FFFF` mirrors `$BFE0-$BFFF` (interrupt vectors come from ROM)

The interrupt vector mirror is essential — when the CPU reads the reset vector at `$FFFE`, it must get the value from ROM at `$BFFE`.

---

## Cartridge ROM Packs

Cartridge ROM packs are mapped at `$C000`, overriding the normal ROM mirror for that range. There are two auto-start mechanisms:

- **Program Paks** tie the cartridge port's CART line to a running clock. Its edges reach PIA1 CB1, which raises FIRQ; BASIC's FIRQ handler then jumps to `$C000`.
- **Disk BASIC** does not use the interrupt. Extended BASIC looks for the signature `DK` at `$C000` during startup and jumps to `$C002`.

8K (`$C000-$DFFF`) and 16K cartridges are supported. The CPU only sees `$C000-$FEFF` of a 16K image, and the interrupt vectors at `$FFE0-$FFFF` must still come from BASIC ROM. Larger cartridges show 16K at a time, chosen by writing its number to `$FF40`.

---

## Debugging Tips

1. **Add a debug monitor** — Single-stepping with register display is invaluable. Breakpoints at known-good ROM addresses let you verify hardware state after initialization.

2. **Dump PIA registers after BASIC boots** — The CRA/CRB values tell you exactly which interrupts BASIC enabled. This is how we discovered the vsync wiring bug.

3. **Compare against a known-good emulator** — XRoar is an excellent reference CoCo emulator. When something works in XRoar but not yours, you know it's your bug.

4. **Write regression tests** — Isolate CPU instruction sequences that trigger bugs. Our scroll loop test catches the `CPU_SET_D` macro bug:
   ```
   LDX  #$0420       ; start of screen + 32
   LDD  32,X         ; load from 32 bytes ahead
   STD  ,X++         ; store and advance
   CMPX #$05E0       ; end of scroll region?
   BLT  loop
   ```

5. **Watch for dual-purpose registers** — PIA1 Port B controls both VDG mode AND the DAC... except the DAC is actually on Port A. Documentation can be misleading.

6. **Check the keyboard matrix** — If keyboard input doesn't work, verify that PIA0 Port A reads the correct row for the column selected on Port B. The CoCo uses active-low scanning.

---

## Build Environment

- **Language:** C11
- **Build system:** CMake 3.16+
- **SDL2:** Optional, auto-detected. Install via vcpkg:
  ```
  vcpkg install sdl2:x64-windows
  cmake -B build -S . -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
  ```
- **Tests:** Custom test framework, 92+ tests covering CPU instructions, bus, PIA, SAM, and loader

---

## Resources

- [Lomont's CoCo Hardware Programming](https://www.lomont.org/software/misc/coco/Lomont_CoCoHardware.pdf) — Comprehensive hardware reference
- [CoCo Technical Reference Manual](https://archive.org/download/ETC2052/TRS-80%20Color%20Computer%20Technical%20Reference%20Manual_text.pdf) — Official Tandy documentation
- [XRoar Emulator](https://www.6809.org.uk/xroar/) — Excellent reference emulator for testing against
- [MC6821 PIA Datasheet](http://www.6502.org/documents/datasheets/motorola/motorola_mc6821_pia.pdf) — Essential for understanding control register bits
- [MC6847 VDG Datasheet](https://cdn.datasheetspdf.com/pdf-down/M/C/6/MC6847-Motorola.pdf) — Graphics mode definitions

# EMU09 CoCo Emulator — Implementation Plan: Disk & Cassette Support

## Goal

Support Disk Extended Color BASIC for loading/saving files from virtual floppy
disk images (.DSK files in JVC format). Use [dsktools](https://github.com/mseminatore/dsktools)
as a companion tool for creating and managing .DSK images on the host side.

Secondary: cassette file I/O (CLOAD/CSAVE) via .CAS files.

---

## Architecture Overview

```
                        emu09
                          │
    ┌─────────────────────┼───────────────────────┐
    │                     │                       │
 Cartridge ROM       WD1793 FDC              Cassette I/O
 at $C000            at $FF48-$FF4B          (ROM trap)
 (already done)      + DSKREG $FF40              │
    │                     │                       │
 Disk Extended       .DSK file              .CAS file
 BASIC ROM           (raw sector I/O)       (byte-level)
    │                     │
    └──── BASIC disk ─────┘
         commands work
         (DIR, LOAD, SAVE, etc.)

 Host side: dsktools creates/manages .DSK files
```

---

## Feature 1: WD1793 FDC Emulation (Disk Controller)

### Hardware to Emulate

The CoCo disk controller maps to two address ranges:

**$FF40 — DSKREG Control Latch** (active when disk controller present):

| Bit | Function            |
|-----|---------------------|
| 7   | HALT enable         |
| 6   | Drive 3 select      |
| 5   | Density / NMI enable|
| 4   | Write precomp       |
| 3   | Motor on            |
| 2   | Drive 2 select      |
| 1   | Drive 1 select      |
| 0   | Drive 0 select      |

**$FF48-$FF4B — WD1793 Registers:**

| Address | Read           | Write          |
|---------|----------------|----------------|
| $FF48   | Status         | Command        |
| $FF49   | Track          | Track          |
| $FF4A   | Sector         | Sector         |
| $FF4B   | Data           | Data           |

**Interrupt/DMA signals:**
- **INTRQ** → NMI (command completion) — enabled via DSKREG bit 5 on some controllers
- **DRQ** → CPU HALT (data ready) — when DSKREG bit 0 is set, DRQ halts the CPU
  so Disk BASIC can use a simple `LDA $FF4B` after a read command and the CPU
  will wait until data is ready

### WD1793 Commands to Implement

| Type | Command         | Code    | Needed by Disk BASIC |
|------|-----------------|---------|---------------------|
| I    | Restore         | 0x0x    | Yes — seek to track 0 |
| I    | Seek            | 0x1x    | Yes — seek to track N |
| I    | Step            | 0x2x-3x| Rarely              |
| II   | Read Sector     | 0x8x    | Yes — core operation |
| II   | Write Sector    | 0xAx    | Yes — core operation |
| III  | Read Address    | 0xCx    | Format verification  |
| III  | Read Track      | 0xEx    | Formatting only      |
| III  | Write Track     | 0xFx    | DSKINI (format)      |
| IV   | Force Interrupt | 0xDx    | Yes — abort/reset    |

**Minimum viable set:** Restore, Seek, Read Sector, Write Sector, Force Interrupt.

### .DSK File Format (JVC)

Simple raw sector dump — no header (as used by dsktools):
- 35 tracks × 18 sectors × 256 bytes = 161,280 bytes
- Track offset = track × 18 × 256 = track × 4608
- Sector offset = (sector - 1) × 256
- Total offset = track_offset + sector_offset

Reads/writes go directly to the .DSK file at the computed offset.

### DRQ/HALT Mechanism

Disk BASIC uses a critical trick: when a Read Sector command is issued, DRQ goes
high for each byte. With HALT enabled (DSKREG bit 0), the CPU halts until DRQ.
The ROM code is structured as:

```
    STA  $FF48       ; issue Read Sector command
    LDA  $FF4B       ; CPU halts here until DRQ → reads byte
    STA  ,X+         ; store it
    ... (repeat 256 times)
```

**Simplified emulation approach:** Instead of cycle-accurate DRQ timing, when a
Read Sector command is issued:
1. Load the entire 256-byte sector from .DSK into an internal buffer
2. Set DRQ for each byte read from $FF4B
3. If HALT is enabled, the CPU step loop detects `halt_line` and waits — but
   we can skip the wait and just serve data immediately from the buffer
4. After 256 bytes, clear DRQ, set INTRQ, trigger NMI

### Implementation

**New files:**
- `src/devices/fdc.h` — FDC struct, API
- `src/devices/fdc.c` — WD1793 emulation + DSKREG latch

**Modified files:**
- `src/coco.h` — Add `fdc_t *fdc` field
- `src/coco.c` — Register FDC device at $FF40-$FF4F, wire NMI/HALT
- `src/cpu.h` — Add `halt_line` field (DRQ → HALT)
- `src/cpu.c` — Check `halt_line` in step loop, skip execution when halted
- `src/main.c` — Add `-disk FILE` CLI option
- `CMakeLists.txt` — Add fdc.c

### Todos

- [x] **fdc-device**: Create fdc.h/fdc.c with WD1793 registers, DSKREG latch,
      .DSK file backing. Implement Restore, Seek, Read Sector, Write Sector,
      Force Interrupt commands. Internal 256-byte sector buffer.
- [x] **cpu-halt**: Add halt_line to cpu_t. When halt_line is true, cpu_step()
      returns without executing (0 cycles). FDC clears halt when data served.
- [x] **fdc-wiring**: Register FDC on bus at $FF40-$FF4F in coco.c. Wire
      INTRQ → cpu_trigger_nmi(). Wire DRQ → cpu.halt_line. Add fdc pointer
      to coco_t. Add `-disk FILE` CLI flag.
- [x] **fdc-test**: Test sector read/write round-trip with a small .DSK image.
      Test Restore sets track to 0. Test Force Interrupt clears busy.

---

## Feature 2: Cassette I/O via .CAS Files

### Problem

CLOAD/CSAVE don't work. The cassette hardware uses bit-level timing through
PIA1 that is extremely difficult to emulate at the hardware level (1200/2400 Hz
tone encoding, bit-by-bit sampling).

### Approach: ROM Vector Trapping

Instead of hardware-level cassette emulation, intercept at the BASIC ROM level.
Color BASIC uses RAM vectors for cassette I/O:

- `$A006` — BLKIN (read a block from cassette)
- `$A008` — BLKOUT (write a block to cassette)

These are indirect jump vectors in the ROM dispatch table. We can trap writes
to these addresses or intercept when the CPU hits specific ROM addresses for
cassette routines.

**Simpler approach:** Trap the specific ROM subroutine entry points for
CSAVE ($A7D1) and CLOAD ($A748) — when the CPU reaches these addresses, we
intercept, perform the file I/O directly from .CAS file, update BASIC's
internal state, and return as if the operation completed.

### .CAS File Format

A .CAS file contains raw cassette data blocks:
- **Leader**: $55 bytes (sync)
- **Sync byte**: $3C
- **Block type**: $00=filename, $01=data, $FF=EOF
- **Length**: 1 byte
- **Data**: `length` bytes
- **Checksum**: 1 byte (sum of type + length + data)
- **Leader + sync** between blocks

### Implementation

**New files:**
- `src/devices/cassette.h` — Cassette device API
- `src/devices/cassette.c` — .CAS file read/write, block-level I/O

**Modified files:**
- `src/coco.h` — Add cassette state
- `src/coco.c` — ROM address trapping in coco_tick or via bus device
- `src/main.c` — Add `-cas FILE` CLI option

### Todos

- [ ] **cas-device**: Create cassette.h/cassette.c with .CAS file reader/writer.
      Parse leader/sync/block structure. Provide block-level read/write API.
- [ ] **cas-trap**: Implement ROM address trapping for CLOAD/CSAVE entry points.
      When CPU PC hits the cassette routine address, intercept and perform
      .CAS file I/O instead. Update CPU registers and return.
- [ ] **cas-motor**: Wire PIA1 CB2 output to cassette motor state (already
      partially done via CA2/CB2 output modes). Use motor state to gate
      cassette operations.
- [ ] **cas-cli**: Add `-cas FILE` CLI option to mount a .CAS file.

---

## Feature 3: dsktools Integration

### Approach

Keep dsktools as a **separate companion tool**, not embedded in the emulator.
Users create and manage .DSK files with dsktools, then mount them in emu09:

```bash
# Host side: create a disk and add files
dsktools new mydisk.dsk
dsktools add mydisk.dsk myprogram.bas

# Emulator: boot Disk BASIC with the disk mounted
emu09 -basic roms/bas11.rom -extbasic roms/extbas10.rom \
      -cartridge roms/disk11.rom -disk mydisk.dsk
```

The emulator accesses the .DSK file at the raw sector level (track × 18 + sector)
× 256 bytes. No need to link dsktools into the emulator — both tools operate on
the same .DSK file format.

### Todo

- [x] **dsk-docs**: Document the workflow: dsktools for host-side disk management,
      emu09 `-disk` flag for mounting in the emulator. Add examples to README.

### ROM Extraction Note

The `rsdos.bin` file is a DECB `.bin` wrapper containing a MTP ROM loader utility
(first 4190 bytes) followed by the raw 8K Disk Extended Color BASIC 1.0 ROM.
The ROM was extracted to `roms/disk10.rom` by stripping the 4190-byte loader prefix.

Boot command:
```
emu09 -basic roms\bas11.rom -extbasic roms\extbas10.rom -cartridge roms\disk10.rom -disk mydisk.dsk
```

---

## Implementation Order & Dependencies

```
1. cpu-halt  ──────────────────┐
                               ├──→ 3. fdc-wiring ──→ 4. fdc-test
2. fdc-device ─────────────────┘
                                     5. dsk-docs

6. cas-device ──→ 7. cas-trap ──→ 8. cas-motor ──→ 9. cas-cli
```

**Phase 1 (Disk — high priority):** Items 1-5. This enables Disk Extended BASIC.
**Phase 2 (Cassette — lower priority):** Items 6-9. Nice-to-have for tape software.

---

## Testing Strategy

1. **FDC unit tests**: Read/write sectors to a test .DSK, verify data round-trips
2. **Integration test**: Boot Disk BASIC ROM, verify it initializes without hanging
3. **DIR command**: Create a .DSK with dsktools containing a test file, boot
   Disk BASIC, type `DIR` — should list the file
4. **LOAD/SAVE**: `SAVE "TEST"` then `LOAD "TEST",R` — should round-trip a
   BASIC program
5. **Cassette**: `CSAVE "TEST"` creates a .CAS file, `CLOAD` reads it back

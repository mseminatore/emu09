#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <signal.h>
#include "monitor.h"
#include "disasm.h"
#include "loader.h"
#include "coco.h"
#include "state.h"

static volatile sig_atomic_t break_requested = 0;
static monitor_t *active_monitor = NULL;

static void signal_handler(int sig) {
    (void)sig;
    break_requested = 1;
    signal(SIGINT, signal_handler);
}

void monitor_install_signal_handler(monitor_t *mon) {
    active_monitor = mon;
    signal(SIGINT, signal_handler);
}

void monitor_init(monitor_t *mon, cpu_t *cpu, bus_t *bus) {
    mon->cpu = cpu;
    mon->bus = bus;
    mon->bp_count = 0;
    mon->running = false;
    mon->coco = NULL;
    mon->has_deferred = false;
    mon->deferred_file[0] = '\0';
    mon->deferred_fmt = LOAD_FMT_AUTO;
    mon->deferred_exec = 0;
    mon->has_deferred_exec = false;
    mon->auto_start = false;
    memset(mon->bp_active, 0, sizeof(mon->bp_active));
}

static void print_cc(uint8_t cc) {
    printf("%c%c%c%c%c%c%c%c",
        (cc & CC_E) ? 'E' : '.',
        (cc & CC_F) ? 'F' : '.',
        (cc & CC_H) ? 'H' : '.',
        (cc & CC_I) ? 'I' : '.',
        (cc & CC_N) ? 'N' : '.',
        (cc & CC_Z) ? 'Z' : '.',
        (cc & CC_V) ? 'V' : '.',
        (cc & CC_C) ? 'C' : '.');
}

/* The registers that only the 6309 has */
static void print_6309(const cpu_t *cpu) {
    printf("E=%02X F=%02X W=%04X  V=%04X  MD=%02X [%s%s%s%s]\n",
           cpu->e, cpu->f, CPU_W(cpu), cpu->v, cpu->md,
           (cpu->md & MD_NM) ? "native mode" : "6809 mode",
           (cpu->md & MD_FM) ? ", FIRQ saves all" : "",
           (cpu->md & MD_IL) ? ", illegal instruction" : "",
           (cpu->md & MD_DZ) ? ", division by 0" : "");
}

static void cmd_registers(monitor_t *mon, const char *args) {
    cpu_t *cpu = mon->cpu;

    if (args && *args) {
        /* set register: r <reg> <val> */
        char reg[8];
        unsigned int val;
        if (sscanf(args, "%7s %x", reg, &val) == 2) {
            /* convert to uppercase */
            for (char *p = reg; *p; p++) *p = (char)toupper((unsigned char)*p);

            if (strcmp(reg, "A") == 0) cpu->a = (uint8_t)val;
            else if (strcmp(reg, "B") == 0) cpu->b = (uint8_t)val;
            else if (strcmp(reg, "D") == 0) CPU_SET_D(cpu, (uint16_t)val);
            else if (strcmp(reg, "X") == 0) cpu->x = (uint16_t)val;
            else if (strcmp(reg, "Y") == 0) cpu->y = (uint16_t)val;
            else if (strcmp(reg, "U") == 0) cpu->u = (uint16_t)val;
            else if (strcmp(reg, "S") == 0) cpu->s = (uint16_t)val;
            else if (strcmp(reg, "PC") == 0) cpu->pc = (uint16_t)val;
            else if (strcmp(reg, "DP") == 0) cpu->dp = (uint8_t)val;
            else if (strcmp(reg, "CC") == 0) cpu->cc = (uint8_t)val;
            else if (cpu->is_6309 && strcmp(reg, "E") == 0) cpu->e = (uint8_t)val;
            else if (cpu->is_6309 && strcmp(reg, "F") == 0) cpu->f = (uint8_t)val;
            else if (cpu->is_6309 && strcmp(reg, "W") == 0) CPU_SET_W(cpu, (uint16_t)val);
            else if (cpu->is_6309 && strcmp(reg, "V") == 0) cpu->v = (uint16_t)val;
            else if (cpu->is_6309 && strcmp(reg, "MD") == 0) cpu->md = (uint8_t)val;
            else { printf("Unknown register: %s\n", reg); return; }
            printf("%s = $%X\n", reg, val);
            return;
        }
    }

    printf("PC=%04X  A=%02X B=%02X D=%04X  X=%04X Y=%04X\n",
           cpu->pc, cpu->a, cpu->b, CPU_D(cpu), cpu->x, cpu->y);
    printf("U=%04X   S=%04X  DP=%02X  CC=%02X [",
           cpu->u, cpu->s, cpu->dp, cpu->cc);
    print_cc(cpu->cc);
    printf("]  cycles=%llu\n", (unsigned long long)cpu->cycles);
    if (cpu->is_6309)
        print_6309(cpu);

    /* show current instruction */
    char disbuf[64];
    disasm_instruction(mon->bus, mon->cpu->is_6309, cpu->pc, disbuf, sizeof(disbuf));
    printf("%04X: %s\n", cpu->pc, disbuf);
}

static void cmd_disasm(monitor_t *mon, const char *args) {
    uint16_t addr = mon->cpu->pc;
    int count = 10;

    if (args && *args) {
        unsigned int a;
        int c;
        if (sscanf(args, "%x %d", &a, &c) >= 1) {
            addr = (uint16_t)a;
            if (c > 0) count = c;
        }
    }

    char buf[64];
    for (int i = 0; i < count; i++) {
        int len = disasm_instruction(mon->bus, mon->cpu->is_6309, addr, buf, sizeof(buf));

        /* show hex bytes */
        printf("%04X: ", addr);
        for (int j = 0; j < 5; j++) {
            if (j < len)
                printf("%02X ", bus_read8(mon->bus, (uint16_t)(addr + j)));
            else
                printf("   ");
        }
        printf(" %s\n", buf);
        addr = (uint16_t)(addr + len);
    }
}

static void cmd_write(monitor_t *mon, const char *args) {
    unsigned int addr, val;
    int used, count = 0;

    if (sscanf(args, "%x%n", &addr, &used) == 1) {
        args += used;
        while (sscanf(args, "%x%n", &val, &used) == 1 && val <= 0xFF) {
            bus_write8(mon->bus, (uint16_t)(addr + count), (uint8_t)val);
            args += used;
            count++;
        }
        while (isspace((unsigned char)*args)) args++;
    }
    if (count == 0 || *args)
        printf("Usage: w <addr> <byte> [byte ...]\n");
    if (count > 0)
        printf("%d byte%s written at $%04X\n", count, count == 1 ? "" : "s", (uint16_t)addr);
}

static void cmd_memory(monitor_t *mon, const char *args) {
    unsigned int addr, val = 0;
    int n = args ? sscanf(args, "%x %x", &addr, &val) : 0;
    if (n < 1) {
        printf("Usage: m <addr> [len]\n");
        return;
    }

    /* hex dump */
    int len = 64;
    if (n >= 2 && val > 0)
        len = val > BUS_MEM_SIZE ? BUS_MEM_SIZE : (int)val;

    uint16_t a = (uint16_t)addr;
    for (int i = 0; i < len; i += 16) {
        printf("%04X: ", (uint16_t)(a + i));
        for (int j = 0; j < 16 && (i + j) < len; j++)
            printf("%02X ", bus_read8(mon->bus, (uint16_t)(a + i + j)));
        printf(" ");
        for (int j = 0; j < 16 && (i + j) < len; j++) {
            uint8_t c = bus_read8(mon->bus, (uint16_t)(a + i + j));
            printf("%c", (c >= 0x20 && c < 0x7F) ? c : '.');
        }
        printf("\n");
    }
}

static void cmd_step(monitor_t *mon) {
    /* A trapped cassette routine runs as a single step, as in cmd_go */
    int cyc = 0;
    do { /* a 6309 block copy goes byte by byte, but is one instruction */
        cyc += mon->coco ? coco_step((coco_t *)mon->coco) : cpu_step(mon->cpu);
    } while (mon->cpu->repeating);
    char buf[64];
    disasm_instruction(mon->bus, mon->cpu->is_6309, mon->cpu->pc, buf, sizeof(buf));
    printf("[%d cycles] %04X: %s\n", cyc, mon->cpu->pc, buf);

    /* show registers compactly */
    printf("  A=%02X B=%02X X=%04X Y=%04X U=%04X S=%04X CC=",
           mon->cpu->a, mon->cpu->b, mon->cpu->x, mon->cpu->y,
           mon->cpu->u, mon->cpu->s);
    print_cc(mon->cpu->cc);
    printf("\n");
    if (mon->cpu->is_6309) {
        printf("  ");
        print_6309(mon->cpu);
    }
}

static bool check_breakpoint(monitor_t *mon, uint16_t addr) {
    for (int i = 0; i < MONITOR_MAX_BREAKPOINTS; i++) {
        if (mon->bp_active[i] && mon->breakpoints[i] == addr)
            return true;
    }
    return false;
}

/* Load and start the file given on the command line once BASIC is ready, which
 * is when it first polls the keyboard. */
static void run_deferred_load(monitor_t *mon) {
    /* $A000 is BASIC's documented vector to its keyboard routine */
    if (mon->cpu->pc != bus_read16(mon->bus, 0xA000))
        return;
    mon->has_deferred = false;

    load_result_t result;
    if (!loader_load(mon->bus, mon->deferred_file, (load_format_t)mon->deferred_fmt, &result)) {
        fprintf(stderr, "Error: failed to load '%s'\n", mon->deferred_file);
        return;
    }
    printf("Loaded '%s'", mon->deferred_file);
    if (mon->has_deferred_exec || result.has_entry) {
        uint16_t entry = mon->has_deferred_exec ? mon->deferred_exec : result.entry_addr;
        bus_write16(mon->bus, 0x009D, entry); /* BASIC's EXEC address */
        /* Call it like a subroutine: on RTS, BASIC polls the keyboard afresh
         * rather than taking the program's A register as a key */
        mon->cpu->s -= 2;
        bus_write16(mon->bus, mon->cpu->s, mon->cpu->pc);
        mon->cpu->pc = entry;
        printf(", running from $%04X", entry);
    }
    printf("\n");
    fflush(stdout);
}

static void cmd_go(monitor_t *mon, const char *args) {
    if (args && *args) {
        unsigned int addr;
        if (sscanf(args, "%x", &addr) == 1)
            mon->cpu->pc = (uint16_t)addr;
    }

    printf("Running from $%04X... (Ctrl+C to break)\n", mon->cpu->pc);
    fflush(stdout);
    mon->running = true;
    break_requested = 0;
    int step_count = 0;
    bool first = true; /* don't stop again at the breakpoint we resume from */
#ifdef EMU09_SDL
    if (mon->coco)
        ((coco_t *)mon->coco)->sdl_quit = false;
#endif

    while (mon->running && !break_requested) {
        if (mon->has_deferred)
            run_deferred_load(mon);
        if (!first && !mon->cpu->repeating && check_breakpoint(mon, mon->cpu->pc)) {
            printf("Breakpoint at $%04X\n", mon->cpu->pc);
            break;
        }
        first = false;
        if (mon->coco)
            coco_step((coco_t *)mon->coco);
        else
            cpu_step(mon->cpu);
        step_count++;

        /* Only check coco_tick every 256 steps to reduce overhead */
        if (mon->coco && (step_count & 0xFF) == 0) {
            coco_tick((coco_t *)mon->coco);
#ifdef EMU09_SDL
            if (((coco_t *)mon->coco)->sdl_quit) {
                printf("SDL window closed\n");
                break;
            }
#endif
        }
    }

    if (break_requested) {
        printf("\nBreak at $%04X\n", mon->cpu->pc);
        break_requested = 0;
    }
    mon->running = false;

    /* show where we stopped */
    char buf[64];
    disasm_instruction(mon->bus, mon->cpu->is_6309, mon->cpu->pc, buf, sizeof(buf));
    printf("%04X: %s\n", mon->cpu->pc, buf);
}

static void cmd_breakpoint(monitor_t *mon, const char *args) {
    if (!args || !*args) {
        printf("Usage: b <addr>\n");
        return;
    }

    unsigned int addr;
    if (sscanf(args, "%x", &addr) != 1) {
        printf("Invalid address\n");
        return;
    }

    for (int i = 0; i < MONITOR_MAX_BREAKPOINTS; i++) {
        if (!mon->bp_active[i]) {
            mon->bp_active[i] = true;
            mon->breakpoints[i] = (uint16_t)addr;
            mon->bp_count++;
            printf("Breakpoint %d set at $%04X\n", i, (uint16_t)addr);
            return;
        }
    }
    printf("No free breakpoint slots\n");
}

static void cmd_bp_clear(monitor_t *mon, const char *args) {
    if (!args || !*args) {
        /* clear all */
        for (int i = 0; i < MONITOR_MAX_BREAKPOINTS; i++)
            mon->bp_active[i] = false;
        mon->bp_count = 0;
        printf("All breakpoints cleared\n");
        return;
    }

    int n;
    if (sscanf(args, "%d", &n) == 1 && n >= 0 && n < MONITOR_MAX_BREAKPOINTS) {
        mon->bp_active[n] = false;
        printf("Breakpoint %d cleared\n", n);
    } else {
        printf("Invalid breakpoint number\n");
    }
}

static void cmd_bp_list(monitor_t *mon) {
    bool any = false;
    for (int i = 0; i < MONITOR_MAX_BREAKPOINTS; i++) {
        if (mon->bp_active[i]) {
            printf("  %d: $%04X\n", i, mon->breakpoints[i]);
            any = true;
        }
    }
    if (!any) printf("No breakpoints set\n");
}

static void cmd_reset(monitor_t *mon) {
    if (mon->coco) {
        coco_reset((coco_t *)mon->coco);
    }
    cpu_reset(mon->cpu);
    printf("Hardware reset\n");
    cmd_registers(mon, NULL);
}

static void cmd_load(monitor_t *mon, const char *args) {
    if (!args || !*args) {
        printf("Usage: l <filename>\n");
        return;
    }

    /* trim leading whitespace */
    while (*args && isspace((unsigned char)*args)) args++;
    char filename[256];
    strncpy(filename, args, sizeof(filename) - 1);
    filename[sizeof(filename) - 1] = '\0';
    /* trim trailing whitespace/newline */
    char *end = filename + strlen(filename) - 1;
    while (end > filename && isspace((unsigned char)*end)) *end-- = '\0';

    load_result_t result;
    if (loader_load(mon->bus, filename, LOAD_FMT_AUTO, &result)) {
        printf("Loaded '%s'", filename);
        if (result.has_entry) {
            printf(", exec=$%04X", result.entry_addr);
        }
        if (mon->coco && result.has_entry) {
            /* Protect program memory: set BASIC's MEMSIZ, STRTAB, FRETOP */
            uint16_t prot = result.entry_addr;
            bus_write16(mon->bus, 0x0027, (uint16_t)(prot - 1)); /* MEMSIZ */
            bus_write16(mon->bus, 0x0023, (uint16_t)(prot - 1)); /* STRTAB */
            bus_write16(mon->bus, 0x0021, (uint16_t)(prot - 1)); /* FRETOP */
            mon->cpu->pc = result.entry_addr;
            printf(", PC=$%04X (BASIC protected below $%04X)",
                   result.entry_addr, prot);
        } else if (result.has_entry) {
            mon->cpu->pc = result.entry_addr;
            printf(", PC=$%04X", result.entry_addr);
        }
        printf("\n");
    } else {
        printf("Error loading '%s'\n", filename);
    }
}

/* True if the command word is exactly this name, ignoring case */
static bool is_command(const char *cmd, const char *name) {
    while (*name && tolower((unsigned char)*cmd) == *name) {
        cmd++;
        name++;
    }
    return !*name && (!*cmd || isspace((unsigned char)*cmd));
}

static void cmd_help(monitor_t *mon) {
    printf("EMU09 Monitor Commands:\n");
    printf("  r               Show registers\n");
    printf("  r <reg> <val>   Set register (hex value)\n");
    printf("  d [addr] [n]    Disassemble n instructions at addr\n");
    printf("  m <addr> [len]  Hex dump memory\n");
    printf("  w <addr> <val>  Write one or more bytes to memory\n");
    printf("  s               Single step\n");
    printf("  g [addr]        Go (run), optionally from addr\n");
    printf("  b <addr>        Set breakpoint\n");
    printf("  bc [n]          Clear breakpoint (all if no n)\n");
    printf("  bl              List breakpoints\n");
    printf("  l <file>        Load file (auto-detect format)\n");
    printf("  reset           Hardware reset (reboot)\n");
    printf("  q               Quit\n");
    printf("  h               This help\n");
    if (mon->coco) {
        printf("CoCo Commands:\n");
        printf("  v               Refresh VDG display\n");
        printf("  sam             Show SAM register state\n");
        printf("  pia             Show PIA0/PIA1 state\n");
        printf("  disk            List mounted disks\n");
        printf("  disk [n] <file> Mount a disk image in drive n (default 0)\n");
        printf("  eject [n]       Remove the disk from drive n (default 0)\n");
        printf("  cas [file]      Mount a cassette image, or remove it if no file\n");
        printf("  rewind          Rewind the cassette tape\n");
        printf("  printer [file]  Print to a file, or stop if no file\n");
        printf("  save [file]     Save the state of the machine (default: %s)\n",
               ((coco_t *)mon->coco)->state_file);
        printf("  restore [file]  Go back to a saved state\n");
    }
}

static void cmd_vdg_refresh(monitor_t *mon) {
    if (!mon->coco) {
        printf("Not in CoCo mode\n");
        return;
    }
    coco_t *c = (coco_t *)mon->coco;
    c->vdg.dirty = true;
    vdg_refresh(&c->vdg, mon->bus, &c->sam);
}

/* Copy a file name argument, dropping surrounding quotes and spaces */
static void copy_filename(char *out, size_t size, const char *args) {
    size_t len = strlen(args);
    while (len > 0 && isspace((unsigned char)args[len - 1])) len--;
    if (len >= 2 && (args[0] == '"' || args[0] == '\'') && args[len - 1] == args[0]) {
        args++;
        len -= 2;
    }
    snprintf(out, size, "%.*s", (int)len, args);
}

/* Parse an optional leading drive number; returns -1 if it is out of range */
static int parse_drive(const char **args) {
    const char *p = *args;
    if (!isdigit((unsigned char)p[0]) || (p[1] && !isspace((unsigned char)p[1])))
        return 0; /* no number: drive 0 */
    int drive = p[0] - '0';
    p++;
    while (isspace((unsigned char)*p)) p++;
    *args = p;
    if (drive >= FDC_NUM_DRIVES) {
        printf("Drive must be 0-%d\n", FDC_NUM_DRIVES - 1);
        return -1;
    }
    return drive;
}

static void cmd_disk(monitor_t *mon, const char *args) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c) {
        printf("Not in CoCo mode\n");
        return;
    }
    if (!*args) {
        for (int i = 0; i < FDC_NUM_DRIVES; i++) {
            fdc_drive_t *drv = &c->fdc.drives[i];
            printf("  %d: %s%s\n", i, drv->file ? drv->name : "(empty)",
                   drv->file && drv->write_protect ? " (read-only)" : "");
        }
        return;
    }
    int drive = parse_drive(&args);
    if (drive < 0)
        return;
    if (!*args) {
        printf("Usage: disk [n] <file>\n");
        return;
    }
    char filename[256];
    copy_filename(filename, sizeof(filename), args);
    coco_mount_disk(c, drive, filename);
}

static void cmd_eject(monitor_t *mon, const char *args) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c) {
        printf("Not in CoCo mode\n");
        return;
    }
    int drive = parse_drive(&args);
    if (drive < 0)
        return;
    if (*args) {
        printf("Usage: eject [n]\n");
        return;
    }
    fdc_unmount_disk(&c->fdc, drive);
    printf("Drive %d is empty\n", drive);
}

static void cmd_cassette(monitor_t *mon, const char *args) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c) {
        printf("Not in CoCo mode\n");
        return;
    }
    if (!*args) {
        cassette_unmount(&c->cassette);
        printf("No cassette mounted\n");
        return;
    }
    char filename[256];
    copy_filename(filename, sizeof(filename), args);
    coco_mount_cassette(c, filename);
}

static void cmd_rewind(monitor_t *mon) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c || !c->cassette.fp) {
        printf("No cassette mounted\n");
        return;
    }
    cassette_rewind(&c->cassette);
    printf("Cassette rewound\n");
}

static void cmd_printer(monitor_t *mon, const char *args) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c) {
        printf("Not in CoCo mode\n");
        return;
    }
    if (!*args) {
        printer_close(&c->printer);
        printf("No printer\n");
        return;
    }
    char filename[256];
    copy_filename(filename, sizeof(filename), args);
    if (printer_open(&c->printer, filename))
        printer_resync(&c->printer, true, mon->cpu->cycles);
}

static void cmd_state(monitor_t *mon, const char *args, bool save) {
    coco_t *c = (coco_t *)mon->coco;
    if (!c) {
        printf("Not in CoCo mode\n");
        return;
    }
    char filename[256];
    copy_filename(filename, sizeof(filename), *args ? args : c->state_file);
    if (save) {
        state_save(c, filename);
    } else if (state_load(c, filename)) {
        mon->has_deferred = false; /* don't start another program in it */
        cmd_registers(mon, NULL);
    }
}

static void cmd_sam_status(monitor_t *mon) {
    if (!mon->coco) {
        printf("Not in CoCo mode\n");
        return;
    }
    sam_t *sam = &((coco_t *)mon->coco)->sam;
    printf("SAM Register: $%04X\n", sam->reg);
    printf("  Video mode (V0-V2): %d\n", sam_get_video_mode(sam));
    printf("  Video base (F0-F6): $%04X\n", sam_get_video_base(sam));
    printf("  Memory size (M0-M1): %d\n", sam_get_memory_size(sam));
    static const char *const rates[] = { "normal", "double, except RAM", "double", "double" };
    printf("  CPU rate (R0-R1): %d (%s)\n", sam_get_cpu_rate(sam),
           rates[sam_get_cpu_rate(sam)]);
    printf("  RAM at $0000-$7FFF (P1): %s 32K\n", mon->bus->ram_page ? "upper" : "lower");
    printf("  All-RAM mode (TY): %s\n", sam_get_all_ram(sam) ? "YES" : "NO");
}

static void cmd_pia_status(monitor_t *mon) {
    if (!mon->coco) {
        printf("Not in CoCo mode\n");
        return;
    }
    coco_t *c = (coco_t *)mon->coco;

    printf("PIA0 ($FF00-$FF03):\n");
    printf("  DDRA=%02X ORA=%02X CRA=%02X\n", c->pia0.ddra, c->pia0.ora, c->pia0.cra);
    printf("  DDRB=%02X ORB=%02X CRB=%02X\n", c->pia0.ddrb, c->pia0.orb, c->pia0.crb);
    printf("  IRQA=%d IRQB=%d\n", (c->pia0.cra >> 7) & 1, (c->pia0.crb >> 7) & 1);

    printf("PIA1 ($FF20-$FF23):\n");
    printf("  DDRA=%02X ORA=%02X CRA=%02X\n", c->pia1.ddra, c->pia1.ora, c->pia1.cra);
    printf("  DDRB=%02X ORB=%02X CRB=%02X\n", c->pia1.ddrb, c->pia1.orb, c->pia1.crb);
    printf("  IRQA=%d IRQB=%d\n", (c->pia1.cra >> 7) & 1, (c->pia1.crb >> 7) & 1);
}

void monitor_run(monitor_t *mon) {
    char line[256];

    printf("EMU09 - 6809 Emulator\n");
    printf("Type 'h' for help\n\n");
    cmd_registers(mon, NULL);
    printf("\n");

    if (mon->auto_start) {
        cmd_go(mon, NULL);
    }

    while (1) {
        printf("emu09> ");
        fflush(stdout);

        if (!fgets(line, sizeof(line), stdin))
            break;

        /* trim newline */
        char *nl = strchr(line, '\n');
        if (nl) *nl = '\0';

        /* skip blank lines */
        char *cmd = line;
        while (*cmd && isspace((unsigned char)*cmd)) cmd++;
        if (!*cmd) continue;

        /* parse command */
        char *args = cmd + 1;
        while (*args && !isspace((unsigned char)*args)) args++;
        while (*args && isspace((unsigned char)*args)) args++;

        if (is_command(cmd, "disk"))  { cmd_disk(mon, args); continue; }
        if (is_command(cmd, "eject")) { cmd_eject(mon, args); continue; }
        if (is_command(cmd, "cas"))   { cmd_cassette(mon, args); continue; }
        if (is_command(cmd, "printer")) { cmd_printer(mon, args); continue; }
        if (is_command(cmd, "save"))    { cmd_state(mon, args, true); continue; }
        if (is_command(cmd, "restore")) { cmd_state(mon, args, false); continue; }

        switch (cmd[0]) {
        case 'w': case 'W':
            cmd_write(mon, args);
            break;
        case 'r': case 'R':
            if ((cmd[1] == 'e' || cmd[1] == 'E') && (cmd[2] == 's' || cmd[2] == 'S'))
                cmd_reset(mon);
            else if ((cmd[1] == 'e' || cmd[1] == 'E') && (cmd[2] == 'w' || cmd[2] == 'W'))
                cmd_rewind(mon);
            else
                cmd_registers(mon, args);
            break;
        case 'd': case 'D':
            cmd_disasm(mon, args);
            break;
        case 'm': case 'M':
            cmd_memory(mon, args);
            break;
        case 's': case 'S':
            if ((cmd[1] == 'a' || cmd[1] == 'A') && (cmd[2] == 'm' || cmd[2] == 'M'))
                cmd_sam_status(mon);
            else
                cmd_step(mon);
            break;
        case 'g': case 'G':
            cmd_go(mon, args);
            break;
        case 'b': case 'B':
            if (cmd[1] == 'c' || cmd[1] == 'C') {
                args = cmd + 2;
                while (*args && isspace((unsigned char)*args)) args++;
                cmd_bp_clear(mon, args);
            } else if (cmd[1] == 'l' || cmd[1] == 'L') {
                cmd_bp_list(mon);
            } else {
                cmd_breakpoint(mon, args);
            }
            break;
        case 'l': case 'L':
            cmd_load(mon, args);
            break;
        case 'v': case 'V':
            cmd_vdg_refresh(mon);
            break;
        case 'q': case 'Q':
            printf("Bye!\n");
            return;
        case 'p': case 'P':
            if ((cmd[1] == 'i' || cmd[1] == 'I') && (cmd[2] == 'a' || cmd[2] == 'A'))
                cmd_pia_status(mon);
            else
                printf("Unknown command. Type 'h' for help.\n");
            break;
        case 'h': case 'H': case '?':
            cmd_help(mon);
            break;
        default:
            printf("Unknown command '%c'. Type 'h' for help.\n", cmd[0]);
            break;
        }
    }
}

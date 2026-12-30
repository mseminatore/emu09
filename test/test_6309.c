#include <stdio.h>
#include <string.h>
#include "test.h"
#include "cpu.h"
#include "bus.h"

static bus_t bus;
static cpu_t cpu;

#define CODE  0x1000
#define TRAP  0x3000
#define FLAGS (CC_N | CC_Z | CC_V | CC_C)

static void setup(const char *code, int length, uint8_t md) {
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.is_6309 = true;
    cpu.md = md;
    cpu.pc = CODE;
    cpu.s = 0x4000;
    cpu.cc = 0;
    memcpy(&bus.ram[CODE], code, (size_t)length);
    bus_write16(&bus, 0xFFF0, TRAP);
}
#define SETUP(code, md) setup(code, (int)sizeof(code) - 1, md)

static uint32_t reg_q(void) {
    return ((uint32_t)CPU_D(&cpu) << 16) | CPU_W(&cpu);
}

static void load_q(uint32_t val) {
    CPU_SET_D(&cpu, (uint16_t)(val >> 16));
    CPU_SET_W(&cpu, (uint16_t)val);
}

static bool flags_are(uint8_t flags) {
    return (cpu.cc & FLAGS) == flags;
}

/* Cycles of one instruction in 6809 mode, then in native mode */
static bool takes(const char *code, int length, int emulation, int native) {
    int cycles[2];
    for (int md = 0; md <= 1; md++) {
        setup(code, length, (uint8_t)md);
        cpu.x = 0x2000;
        bus.ram[0x2000] = 1; /* not zero, for the divisions */
        bus.ram[0x2001] = 1;
        cycles[md] = cpu_step(&cpu);
    }
    if (cycles[0] == emulation && cycles[1] == native)
        return true;
    printf("\n  %02X %02X: %d/%d cycles, expected %d/%d\n", (uint8_t)code[0], (uint8_t)code[1],
           cycles[0], cycles[1], emulation, native);
    return false;
}
#define TAKES(text, code, emulation, native) \
    TESTEX(text, takes(code, (int)sizeof(code) - 1, emulation, native))

static void test_registers(void) {
    SUITE("W, Q and V");
    SETUP("\xCD\x12\x34\x56\x78", 0);
    cpu_step(&cpu);
    TESTEX("LDQ immediate", reg_q() == 0x12345678 && cpu.pc == CODE + 5);

    SETUP("\x10\xDD\x20\x10\xDC\x20", 0);
    cpu.dp = 0x20;
    load_q(0x89ABCDEF);
    cpu_step(&cpu);
    TESTEX("STQ writes the high byte first", bus.ram[0x2020] == 0x89 && bus.ram[0x2023] == 0xEF);
    load_q(0);
    cpu_step(&cpu);
    TESTEX("LDQ direct", reg_q() == 0x89ABCDEF && flags_are(CC_N));

    SETUP("\x14", 0);
    load_q(0x00008000);
    cpu_step(&cpu);
    TESTEX("SEXW extends W into D", reg_q() == 0xFFFF8000 && flags_are(CC_N));

    SETUP("\x10\x38\x10\x3B", 0);
    CPU_SET_W(&cpu, 0x1234);
    cpu_step(&cpu);
    TESTEX("PSHSW", cpu.s == 0x3FFE && bus_read16(&bus, 0x3FFE) == 0x1234);
    cpu.u = 0x3FFE;
    CPU_SET_W(&cpu, 0);
    cpu_step(&cpu);
    TESTEX("PULUW", CPU_W(&cpu) == 0x1234 && cpu.u == 0x4000);

    SUITE("TFR and EXG");
    SETUP("\x1F\x67\x1F\x71\x1F\xC6", 0); /* W,V  V,X  0,W */
    CPU_SET_W(&cpu, 0xBEEF);
    cpu_step(&cpu);
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("W to V to X, and zero to W", cpu.v == 0xBEEF && cpu.x == 0xBEEF && CPU_W(&cpu) == 0);
    SETUP("\x1F\x81\x1F\x1B\x1F\x19", 0); /* A,X  X,DP  X,B */
    cpu.a = 0x5A;
    cpu_step(&cpu);
    TESTEX("8 bits to 16 fills both halves", cpu.x == 0x5A5A);
    cpu.x = 0x1234;
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("16 bits to 8: DP gets the high half, B the low", cpu.dp == 0x12 && cpu.b == 0x34);
    SETUP("\x1E\xEF", 0);
    CPU_SET_W(&cpu, 0x1234);
    cpu_step(&cpu);
    TESTEX("EXG E,F", CPU_W(&cpu) == 0x3412);
}

static void test_arithmetic(void) {
    SUITE("Between registers");
    SETUP("\x10\x30\x12", 0); /* ADDR X,Y */
    cpu.x = 0x7000;
    cpu.y = 0x1000;
    cpu_step(&cpu);
    TESTEX("ADDR X,Y", cpu.y == 0x8000 && cpu.x == 0x7000 && flags_are(CC_N | CC_V));
    SETUP("\x10\x30\x91", 0); /* ADDR B,X */
    CPU_SET_D(&cpu, 0x0102);
    cpu.x = 0x1000;
    cpu_step(&cpu);
    TESTEX("ADDR B,X adds all of D", cpu.x == 0x1102);
    SETUP("\x10\x33\x89", 0); /* SBCR A,B */
    CPU_SET_D(&cpu, 0x0100);
    cpu.cc = CC_C;
    cpu_step(&cpu);
    TESTEX("SBCR A,B", cpu.b == 0xFE && flags_are(CC_N | CC_C));
    SETUP("\x10\x37\x01", 0); /* CMPR D,X */
    CPU_SET_D(&cpu, 0x1234);
    cpu.x = 0x1234;
    cpu_step(&cpu);
    TESTEX("CMPR only sets the flags", cpu.x == 0x1234 && flags_are(CC_Z));
    SETUP("\x10\x34\xC1", 0); /* ANDR 0,X */
    cpu.x = 0x1234;
    cpu_step(&cpu);
    TESTEX("ANDR with the zero register", cpu.x == 0 && flags_are(CC_Z));

    SUITE("16-bit arithmetic");
    SETUP("\x10\x89\x00\x00\x10\x82\x00\x01", 0); /* ADCD, SBCD */
    CPU_SET_D(&cpu, 0xFFFF);
    cpu.cc = CC_C;
    cpu_step(&cpu);
    TESTEX("ADCD uses and sets the carry", CPU_D(&cpu) == 0 && flags_are(CC_Z | CC_C));
    cpu_step(&cpu);
    TESTEX("SBCD uses and sets the borrow", CPU_D(&cpu) == 0xFFFE && flags_are(CC_N | CC_C));
    SETUP("\x10\x40", 0);
    CPU_SET_D(&cpu, 0x8000);
    cpu_step(&cpu);
    TESTEX("NEGD of $8000 overflows", CPU_D(&cpu) == 0x8000 && flags_are(CC_N | CC_V | CC_C));
    SETUP("\x10\x59", 0);
    CPU_SET_W(&cpu, 0x8001);
    cpu.cc = CC_C;
    cpu_step(&cpu);
    TESTEX("ROLW", CPU_W(&cpu) == 0x0003 && flags_are(CC_V | CC_C));
    SETUP("\x10\x5A", 0);
    cpu.cc = CC_C;
    cpu_step(&cpu);
    TESTEX("DECW keeps the carry", CPU_W(&cpu) == 0xFFFF && flags_are(CC_N | CC_C));
    SETUP("\x11\x8B\x01\x11\xC0\x01", 0); /* ADDE, SUBF */
    CPU_SET_W(&cpu, 0x7F00);
    cpu_step(&cpu);
    TESTEX("ADDE", cpu.e == 0x80 && flags_are(CC_N | CC_V) && (cpu.cc & CC_H));
    cpu_step(&cpu);
    TESTEX("SUBF", CPU_W(&cpu) == 0x80FF && flags_are(CC_N | CC_C));
}

static void test_mul_div(void) {
    SUITE("Multiply and divide");
    SETUP("\x11\x8F\xFF\xFE", 0); /* MULD #-2 */
    CPU_SET_D(&cpu, 1000);
    cpu_step(&cpu);
    TESTEX("MULD is signed", reg_q() == (uint32_t)-2000 && flags_are(CC_N));

    SETUP("\x11\x8D\x07", 0); /* DIVD #7 */
    CPU_SET_D(&cpu, 100);
    TESTEX("DIVD takes 25 cycles", cpu_step(&cpu) == 25);
    TESTEX("100 / 7 = 14, remainder 2", cpu.b == 14 && cpu.a == 2 && flags_are(0));
    SETUP("\x11\x8D\x07", 0);
    CPU_SET_D(&cpu, (uint16_t)-100);
    TESTEX("A negative number takes a cycle more", cpu_step(&cpu) == 26);
    TESTEX("-100 / 7 = -14, remainder -2",
           cpu.b == (uint8_t)-14 && cpu.a == (uint8_t)-2 && flags_are(CC_N));
    SETUP("\x11\x8D\x02", 0);
    CPU_SET_D(&cpu, 401);
    cpu_step(&cpu);
    TESTEX("8 bits without a sign: V, but a result", cpu.b == 200 && cpu.a == 1 &&
           flags_are(CC_N | CC_V));
    SETUP("\x11\x8D\x02", 0);
    CPU_SET_D(&cpu, (uint16_t)-1000);
    cpu_step(&cpu);
    TESTEX("Too big: V, and D made positive", CPU_D(&cpu) == 1000 && flags_are(CC_N | CC_V));

    SETUP("\x11\x8E\xFF\x9C", 0); /* DIVQ #-100 */
    load_q(1000001);
    cpu_step(&cpu);
    TESTEX("1000001 / -100 = -10000, remainder 1",
           CPU_W(&cpu) == (uint16_t)-10000 && CPU_D(&cpu) == 1 && flags_are(CC_N));
    SETUP("\x11\x8E\xFF\xFF", 0);
    load_q(0x80000000);
    cpu_step(&cpu);
    TESTEX("Most negative number / -1", reg_q() == 0x80000000 && (cpu.cc & CC_V));
}

static void test_memory(void) {
    SUITE("Memory and bits");
    SETUP("\x61\x81\x84\x02\x0F\x20\x0B\x80\x20", 0); /* OIM ,X  AIM direct  TIM direct */
    cpu.x = 0x2020;
    cpu.dp = 0x20;
    bus.ram[0x2020] = 0x18;
    cpu_step(&cpu);
    TESTEX("OIM #$81,,X", bus.ram[0x2020] == 0x99 && cpu.pc == CODE + 3 && flags_are(CC_N));
    cpu_step(&cpu);
    TESTEX("AIM #$0F,$20", bus.ram[0x2020] == 0x09);
    cpu_step(&cpu);
    TESTEX("TIM only tests", bus.ram[0x2020] == 0x09 && flags_are(CC_Z));

    SETUP("\x11\x36\x69\x20\x11\x37\x8A\x20", 0); /* LDBT A,5,1  STBT B, bit 2 to bit 1 */
    cpu.dp = 0x20;
    cpu.b = 0x04;
    bus.ram[0x2020] = 0x20;
    cpu_step(&cpu);
    TESTEX("LDBT copies bit 5 of memory to bit 1 of A", cpu.a == 0x02);
    cpu_step(&cpu);
    TESTEX("STBT copies bit 2 of B to bit 1 of memory", bus.ram[0x2020] == 0x22);

    SUITE("Indexing with the new registers");
    static const struct { uint8_t postbyte; uint16_t addr; uint16_t w; int length; } modes[] = {
        { 0x87, 0x2FFE, 0xFE04, 3 }, /* E,X */
        { 0x8A, 0x3004, 0xFE04, 3 }, /* F,X */
        { 0x8E, 0x2E04, 0xFE04, 3 }, /* W,X */
        { 0x8F, 0xFE04, 0xFE04, 3 }, /* ,W */
        { 0xAF, 0xFE14, 0xFE04, 5 }, /* $10,W */
        { 0xCF, 0xFE04, 0xFE06, 3 }, /* ,W++ */
        { 0xEF, 0xFE02, 0xFE02, 3 }, /* ,--W */
        { 0x90, 0x2222, 0xFE04, 3 }, /* [,W] */
        { 0xB0, 0x2222, 0xFE04, 5 }, /* [$10,W] */
        { 0xD0, 0x2222, 0xFE06, 3 }, /* [,W++] */
        { 0xF0, 0x2222, 0xFE02, 3 }, /* [,--W] */
        { 0x9E, 0x2222, 0xFE04, 3 }, /* [W,X] */
    };
    bool ok = true;
    for (size_t i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        char code[] = "\x10\xAE\x00\x00\x10"; /* LDY */
        code[2] = (char)modes[i].postbyte;
        SETUP(code, 0);
        cpu.x = 0x3000;
        CPU_SET_W(&cpu, 0xFE04);
        if (modes[i].postbyte & 0x10) {
            uint16_t pointer = modes[i].postbyte == 0xB0 ? 0xFE14
                             : modes[i].postbyte == 0xF0 ? 0xFE02
                             : modes[i].postbyte == 0x9E ? 0x2E04 : 0xFE04;
            bus_write16(&bus, pointer, 0x2222);
        }
        bus_write16(&bus, modes[i].addr, 0x5AA5);
        cpu_step(&cpu);
        if (cpu.y != 0x5AA5 || CPU_W(&cpu) != modes[i].w || cpu.pc != CODE + modes[i].length) {
            printf("\n  postbyte $%02X is wrong\n", modes[i].postbyte);
            ok = false;
        }
    }
    TESTEX("E, F and W offsets, and addresses in W", ok);
}

static int run_tfm(const char *code, uint16_t count) {
    setup(code, 3, 0);
    cpu.x = 0x2000;
    cpu.y = 0x2100;
    CPU_SET_W(&cpu, count);
    for (int i = 0; i < 16; i++) {
        bus.ram[0x1FF8 + i] = (uint8_t)(i + 1);
    }
    int cycles = 0;
    do {
        cycles += cpu_step(&cpu);
    } while (cpu.repeating);
    return cycles;
}

static void test_tfm(void) {
    SUITE("Block copy");
    int cycles = run_tfm("\x11\x38\x12", 4);
    TESTEX("TFM X+,Y+ copies", memcmp(&bus.ram[0x2000], &bus.ram[0x2100], 4) == 0 &&
           bus.ram[0x2104] == 0);
    TESTEX("Registers move on, and W is 0",
           cpu.x == 0x2004 && cpu.y == 0x2104 && CPU_W(&cpu) == 0);
    TESTEX("6 cycles and 3 for each byte", cycles == 18 && cpu.pc == CODE + 3);
    run_tfm("\x11\x39\x12", 4);
    TESTEX("TFM X-,Y- goes down", cpu.x == 0x1FFC && cpu.y == 0x20FC &&
           memcmp(&bus.ram[0x1FFD], &bus.ram[0x20FD], 4) == 0);
    run_tfm("\x11\x3A\x12", 4);
    TESTEX("TFM X+,Y writes to one address", cpu.x == 0x2004 && cpu.y == 0x2100 &&
           bus.ram[0x2100] == 12);
    run_tfm("\x11\x3B\x12", 4);
    TESTEX("TFM X,Y+ fills", cpu.x == 0x2000 && cpu.y == 0x2104 && bus.ram[0x2103] == 9);

    SETUP("\x11\x38\x12", 0);
    CPU_SET_W(&cpu, 4);
    bus_write16(&bus, 0xFFF8, 0x5000);
    bus.ram[0x5000] = 0x3B; /* RTI */
    cpu_step(&cpu);
    cpu_set_irq(&cpu, true);
    cpu_step(&cpu);
    TESTEX("An interrupt comes in between", cpu.pc == 0x5000 && CPU_W(&cpu) == 3 &&
           bus_read16(&bus, 0x3FFE) == CODE);
    cpu_set_irq(&cpu, false);
    cpu_step(&cpu);
    do {
        cpu_step(&cpu);
    } while (cpu.repeating);
    TESTEX("The copy goes on afterwards", CPU_W(&cpu) == 0 && cpu.x == 4 && cpu.pc == CODE + 3);
}

static void test_native_mode(void) {
    SUITE("Native mode");
    SETUP("\x11\x3D\x03", 0);
    cpu_step(&cpu);
    TESTEX("LDMD turns it on", cpu.md == (MD_NM | MD_FM));
    bus_write16(&bus, 0xFFFE, 0x1234);
    cpu_reset(&cpu);
    TESTEX("Reset turns it off", cpu.md == 0);

    for (int md = 0; md <= 1; md++) {
        SETUP("\x3F", (uint8_t)md);
        bus_write16(&bus, 0xFFFA, 0x5000);
        bus.ram[0x5000] = 0x3B; /* RTI */
        load_q(0x11223344);
        cpu.dp = 0x55;
        cpu.x = 0x6677;
        int cycles = cpu_step(&cpu);
        if (md) {
            TESTEX("SWI saves 14 bytes in native mode", cpu.s == 0x3FF2 && cycles == 21);
            TESTEX("in the order CC A B E F DP",
                   memcmp(&bus.ram[0x3FF3], "\x11\x22\x33\x44\x55\x66\x77", 7) == 0);
        } else {
            TESTEX("SWI saves 12 bytes in 6809 mode", cpu.s == 0x3FF4 && cycles == 19);
        }
        load_q(0);
        cpu.dp = 0;
        cpu.x = 0;
        cycles = cpu_step(&cpu);
        TESTEX("RTI restores them", reg_q() == (md ? 0x11223344 : 0x11220000) &&
               cpu.dp == 0x55 && cpu.x == 0x6677 && cpu.s == 0x4000 && cpu.pc == CODE + 1 &&
               cycles == (md ? 17 : 15));
    }

    SETUP("\x12", MD_FM);
    bus_write16(&bus, 0xFFF6, 0x5000);
    cpu_set_firq(&cpu, true);
    cpu_step(&cpu);
    TESTEX("FIRQ can save everything", cpu.s == 0x3FF4 && (bus.ram[0x3FF4] & CC_E));

    SUITE("Cycles in 6809 and native mode");
    TAKES("NOP", "\x12", 2, 1);
    TAKES("ABX", "\x3A", 3, 1);
    TAKES("CLRD", "\x10\x4F", 3, 2);
    TAKES("TFR X,Y", "\x1F\x12", 6, 4);
    TAKES("LDA direct", "\x96\x00", 4, 3);
    TAKES("ADDD direct", "\xD3\x00", 6, 4);
    TAKES("LDD extended", "\xFC\x20\x00", 6, 5);
    TAKES("ADDW extended", "\x10\xBB\x20\x00", 8, 6);
    TAKES("LDA D,X", "\xA6\x8B", 8, 6);
    TAKES("LDW ,X++", "\x10\xA6\x81", 9, 8);
    TAKES("LDE ,X", "\x11\xA6\x84", 5, 5);
    TAKES("JSR ,X", "\xAD\x84", 7, 6);
    TAKES("TST extended", "\x7D\x20\x00", 7, 5);
    TAKES("OIM direct", "\x01\x01\x00", 6, 6);
    TAKES("TIM ,X", "\x6B\x01\x84", 5, 5);
    TAKES("PSHS D,X", "\x34\x16", 9, 8);
    TAKES("LBNE taken", "\x10\x26\x00\x10", 6, 5);
    TAKES("BAND", "\x11\x30\x40\x00", 7, 6);
    TAKES("LDQ ,X", "\x10\xEC\x84", 8, 8);
    TAKES("DIVQ ,X", "\x11\xAE\x84", 36, 36);
}

static bool traps(const char *code, int length, uint16_t pushed_pc, uint8_t flag) {
    setup(code, length, MD_NM);
    cpu.cc = 0;
    cpu_step(&cpu);
    return cpu.pc == TRAP && cpu.md == (MD_NM | flag) && cpu.s == 0x3FF2 &&
           bus_read16(&bus, 0x3FFE) == pushed_pc && !(cpu.cc & (CC_I | CC_F));
}
#define TRAPS(text, code, pushed_pc, flag) \
    TESTEX(text, traps(code, (int)sizeof(code) - 1, pushed_pc, flag))

static void test_traps(void) {
    SUITE("Error trap");
    TRAPS("Illegal instruction", "\x4E", CODE + 1, MD_IL);
    TRAPS("Illegal after $10", "\x10\x20", CODE + 2, MD_IL);
    TRAPS("Illegal indexed mode", "\xA6\x92", CODE + 2, MD_IL);
    TRAPS("TFM with PC", "\x11\x38\x15", CODE + 3, MD_IL);
    TRAPS("DIVD by zero", "\x11\x8D\x00", CODE + 3, MD_DZ);
    TRAPS("DIVQ by zero", "\x11\x8E\x00\x00", CODE + 4, MD_DZ);

    SETUP("\x11\x3C\x80\x11\x3C\x40\x11\x3C\x40", MD_NM | MD_IL);
    cpu_step(&cpu);
    TESTEX("BITMD: it was no division by zero", flags_are(CC_Z));
    cpu_step(&cpu);
    TESTEX("BITMD: it was an illegal instruction", flags_are(0));
    cpu_step(&cpu);
    TESTEX("Testing the flag cleared it", flags_are(CC_Z) && cpu.md == MD_NM);

    SUITE("As a 6809");
    SETUP("\x14\xCD\x11\x3D\x01", 0);
    cpu.is_6309 = false;
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("6309 instructions are skipped", cpu.pc == CODE + 2 && cpu.s == 0x4000);
    cpu_step(&cpu);
    TESTEX("There is no native mode", cpu.md == 0 && cpu.pc == CODE + 4);
}

void test_6309_main(void) {
    MODULE("6309");
    test_registers();
    test_arithmetic();
    test_mul_div();
    test_memory();
    test_tfm();
    test_native_mode();
    test_traps();
}

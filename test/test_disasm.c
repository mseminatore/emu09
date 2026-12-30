#include <stdio.h>
#include <string.h>
#include "test.h"
#include "cpu.h"
#include "disasm.h"

static bus_t bus;
static bool is_6309;

/* Disassembly of these bytes at $1000 */
static bool shows(const char *bytes, int count, const char *text) {
    char buf[64];
    memset(bus.ram, 0, sizeof(bus.ram));
    memcpy(&bus.ram[0x1000], bytes, (size_t)count);
    int length = disasm_instruction(&bus, is_6309, 0x1000, buf, sizeof(buf));
    if (length == count && strcmp(buf, text) == 0)
        return true;
    printf("\n  got '%s' (%d bytes), expected '%s' (%d bytes)\n", buf, length, text, count);
    return false;
}
#define SHOWS(bytes, text) TESTEX(text, shows(bytes, (int)sizeof(bytes) - 1, text))

/* Instructions that change the PC, or wait */
static bool jumps(int page, int op) {
    if (op >= 0x20 && op <= 0x2F) return true;
    if (op == 0x3F) return true;
    if (page) return false;
    return op == 0x0E || op == 0x6E || op == 0x7E || op == 0x16 || op == 0x17 ||
           op == 0x39 || op == 0x3B || op == 0x3C || op == 0x13 || op == 0x8D ||
           op == 0x9D || op == 0xAD || op == 0xBD;
}

static bool length_matches_cpu(const uint8_t *code) {
    cpu_t cpu;
    char buf[64];
    memset(bus.ram, 0, sizeof(bus.ram));
    memcpy(&bus.ram[0x1000], code, 5);
    int length = disasm_instruction(&bus, is_6309, 0x1000, buf, sizeof(buf));

    cpu_init(&cpu, &bus);
    cpu.is_6309 = is_6309;
    cpu.pc = 0x1000;
    cpu.s = cpu.u = cpu.x = cpu.y = 0x4000;
    cpu.cc = CC_I | CC_F;
    cpu.md = 0;
    cpu_step(&cpu);
    if (cpu.md) /* the 6309 trapped it: the disassembler should know */
        return strstr(buf, "???") || strstr(buf, "TFM   ?") || strstr(buf, "DIV");
    if (cpu.pc == 0x1000 + length)
        return true;
    printf("\n  %02X %02X %02X: '%s' is %d bytes, CPU uses %d\n",
           code[0], code[1], code[2], buf, length, cpu.pc - 0x1000);
    return false;
}

static void test_lengths(void) {
    SUITE("Lengths agree with the CPU");
    bool ok = true;
    for (int op = 0; op < 256; op++) {
        uint8_t code[5] = { (uint8_t)op, 0x84, 0, 0, 0 };
        if (op == 0x35 || op == 0x37) code[1] = 0x06; /* don't pull PC */
        if (op == 0x1E || op == 0x1F) code[1] = 0x89;
        if (op != 0x10 && op != 0x11 && !jumps(0, op) && !length_matches_cpu(code))
            ok = false;
    }
    TESTEX("One-byte opcodes", ok);
    ok = true;
    for (int prefix = 0x10; prefix <= 0x11; prefix++) {
        for (int op = 0; op < 256; op++) {
            uint8_t code[5] = { (uint8_t)prefix, (uint8_t)op, 0x84, 0, 0 };
            if (!jumps(1, op) && !length_matches_cpu(code))
                ok = false;
        }
    }
    TESTEX("Opcodes after $10 and $11", ok);
    ok = true;
    for (int postbyte = 0; postbyte < 256; postbyte++) {
        uint8_t code[5] = { 0xA6, (uint8_t)postbyte, 0, 0, 0 };
        if (!length_matches_cpu(code))
            ok = false;
    }
    TESTEX("Indexed postbytes", ok);
}

void test_disasm_main(void) {
    MODULE("Disassembler");
    bus_init(&bus);
    is_6309 = false;

    SUITE("Instruction text");
    SHOWS("\x86\x41", "LDA   #$41");
    SHOWS("\x8E\x12\x34", "LDX   #$1234");
    SHOWS("\x97\x20", "STA   $20");
    SHOWS("\xBD\xA0\x02", "JSR   $A002");
    SHOWS("\x10\x8E\x12\x34", "LDY   #$1234");
    SHOWS("\x10\xCE\x12\x34", "LDS   #$1234");
    SHOWS("\x11\x83\x12\x34", "CMPU  #$1234");
    SHOWS("\x26\xFE", "BNE   $1000");
    SHOWS("\x8D\x10", "BSR   $1012");
    SHOWS("\x10\x27\x00\x10", "LBEQ  $1014");
    SHOWS("\x34\x76", "PSHS  A,B,X,Y,U");
    SHOWS("\x37\xC0", "PULU  S,PC");
    SHOWS("\x1F\x8B", "TFR   A,DP");
    SHOWS("\x4F", "CLRA");

    SUITE("Indexed addressing");
    SHOWS("\xA6\x84", "LDA   ,X");
    SHOWS("\xA6\x3F", "LDA   -1,Y");
    SHOWS("\xA6\xC0", "LDA   ,U+");
    SHOWS("\xEC\xE3", "LDD   ,--S");
    SHOWS("\xA6\x88\x80", "LDA   -128,X");
    SHOWS("\xA6\x89\x01\x00", "LDA   256,X");
    SHOWS("\x30\x8D\x00\x10", "LEAX  $1014,PCR");
    SHOWS("\x6E\x9F\xA0\x00", "JMP   [$A000]");
    SHOWS("\x10\xAE\x8B", "LDY   D,X");

    SUITE("Illegal instructions");
    SHOWS("\x4E", "???  ($4E)");
    SHOWS("\x01", "???  ($01)");
    SHOWS("\x87", "???  ($87)");
    SHOWS("\x10\x03", "???  ($10 $03)");
    SHOWS("\x11\xC3", "???  ($11 $C3)");

    test_lengths();

    is_6309 = true;
    SUITE("6309 instructions");
    SHOWS("\xCD\x12\x34\x56\x78", "LDQ   #$12345678");
    SHOWS("\x14", "SEXW");
    SHOWS("\x1F\x6C", "TFR   W,0");
    SHOWS("\x62\x7F\x84", "AIM   #$7F,,X");
    SHOWS("\x72\x7F\xFF\x22", "AIM   #$7F,$FF22");
    SHOWS("\x10\x30\x12", "ADDR  X,Y");
    SHOWS("\x10\x38", "PSHSW");
    SHOWS("\x10\x5F", "CLRW");
    SHOWS("\x10\x86\x12\x34", "LDW   #$1234");
    SHOWS("\x10\xED\xCF", "STQ   ,W++");
    SHOWS("\x11\x86\x12", "LDE   #$12");
    SHOWS("\x11\xD7\x12", "STF   $12");
    SHOWS("\x11\x38\x12", "TFM   X+,Y+");
    SHOWS("\x11\x3D\x01", "LDMD  #$01");
    SHOWS("\x11\x36\x69\x40", "LDBT  A,5,1,$40");
    SHOWS("\x11\x37\x4D\x40", "STBT  A,5,1,$40");
    SHOWS("\x11\x8E\x12\x34", "DIVQ  #$1234");
    SHOWS("\xA6\x87", "LDA   E,X");
    SHOWS("\xA6\xB0\x00\x10", "LDA   [16,W]");
    SHOWS("\x4E", "???  ($4E)");
    SHOWS("\x8E\x12\x34", "LDX   #$1234");
    test_lengths();
    is_6309 = false;
}

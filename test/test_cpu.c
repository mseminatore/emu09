#include "test.h"
#include "cpu.h"
#include "bus.h"

void test_cpu_main(void) {
    MODULE("CPU");

    bus_t bus;
    cpu_t cpu;

    SUITE("Initialization");
    bus_init(&bus);
    cpu_init(&cpu, &bus);

    TESTEX("A register is 0 after init", cpu.a == 0);
    TESTEX("B register is 0 after init", cpu.b == 0);
    TESTEX("X register is 0 after init", cpu.x == 0);
    TESTEX("Y register is 0 after init", cpu.y == 0);
    TESTEX("CC has I and F flags set", (cpu.cc & (CC_I | CC_F)) == (CC_I | CC_F));
    TESTEX("IRQ line is inactive", cpu.irq_line == false);
    TESTEX("FIRQ line is inactive", cpu.firq_line == false);
    TESTEX("NMI not pending", cpu.nmi_pending == false);

    SUITE("Basic instructions");

    COMMENT("LDA immediate...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    /* LDA #$42 at address 0 */
    bus.ram[0] = 0x86; /* LDA # */
    bus.ram[1] = 0x42;
    cpu.pc = 0;
    cpu.cc = 0;
    int cycles = cpu_step(&cpu);
    TESTEX("LDA #$42 sets A to $42", cpu.a == 0x42);
    TESTEX("LDA #$42 takes 2 cycles", cycles == 2);
    TESTEX("PC advanced to 2", cpu.pc == 2);
    TESTEX("N flag clear for positive value", !(cpu.cc & CC_N));
    TESTEX("Z flag clear for non-zero", !(cpu.cc & CC_Z));

    COMMENT("LDA immediate with zero...");
    bus.ram[2] = 0x86;
    bus.ram[3] = 0x00;
    cycles = cpu_step(&cpu);
    TESTEX("LDA #$00 sets A to 0", cpu.a == 0x00);
    TESTEX("Z flag set for zero", (cpu.cc & CC_Z) != 0);

    COMMENT("LDA immediate with negative...");
    bus.ram[4] = 0x86;
    bus.ram[5] = 0x80;
    cycles = cpu_step(&cpu);
    TESTEX("LDA #$80 sets A to $80", cpu.a == 0x80);
    TESTEX("N flag set for negative", (cpu.cc & CC_N) != 0);
    (void)cycles;

    COMMENT("ADDA immediate...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0;
    bus.ram[0] = 0x86; bus.ram[1] = 0x10; /* LDA #$10 */
    bus.ram[2] = 0x8B; bus.ram[3] = 0x20; /* ADDA #$20 */
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("$10 + $20 = $30", cpu.a == 0x30);
    TESTEX("Carry clear", !(cpu.cc & CC_C));

    COMMENT("ADDA with carry...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0;
    bus.ram[0] = 0x86; bus.ram[1] = 0xFF; /* LDA #$FF */
    bus.ram[2] = 0x8B; bus.ram[3] = 0x01; /* ADDA #$01 */
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("$FF + $01 = $00", cpu.a == 0x00);
    TESTEX("Carry set", (cpu.cc & CC_C) != 0);
    TESTEX("Zero set", (cpu.cc & CC_Z) != 0);

    COMMENT("SUBA immediate...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0;
    bus.ram[0] = 0x86; bus.ram[1] = 0x30; /* LDA #$30 */
    bus.ram[2] = 0x80; bus.ram[3] = 0x10; /* SUBA #$10 */
    cpu_step(&cpu);
    cpu_step(&cpu);
    TESTEX("$30 - $10 = $20", cpu.a == 0x20);

    SUITE("Branch instructions");

    COMMENT("BEQ taken...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = CC_Z; /* Z flag set */
    cpu.pc = 0x100;
    bus.ram[0x100] = 0x27; /* BEQ */
    bus.ram[0x101] = 0x04; /* offset +4 */
    cpu_step(&cpu);
    TESTEX("BEQ taken when Z set", cpu.pc == 0x106);

    COMMENT("BEQ not taken...");
    cpu.cc = 0; /* Z flag clear */
    cpu.pc = 0x100;
    cpu_step(&cpu);
    TESTEX("BEQ not taken when Z clear", cpu.pc == 0x102);

    SUITE("Interrupt injection");

    COMMENT("IRQ when masked...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = CC_I; /* IRQ masked */
    cpu.pc = 0x100;
    bus.ram[0x100] = 0x12; /* NOP */
    cpu_set_irq(&cpu, true);
    cpu_step(&cpu);
    TESTEX("IRQ masked: PC advances normally", cpu.pc == 0x101);

    COMMENT("IRQ when unmasked...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0; /* interrupts enabled */
    cpu.pc = 0x100;
    cpu.s = 0x8000;
    bus.ram[0xFFF8] = 0x02; /* IRQ vector = $0200 */
    bus.ram[0xFFF9] = 0x00;
    cpu_set_irq(&cpu, true);
    cpu_step(&cpu);
    TESTEX("IRQ taken: PC loaded from vector", cpu.pc == 0x0200);
    TESTEX("IRQ masks further IRQs", (cpu.cc & CC_I) != 0);

    COMMENT("FIRQ when unmasked...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0;
    cpu.pc = 0x100;
    cpu.s = 0x8000;
    bus.ram[0xFFF6] = 0x03; /* FIRQ vector = $0300 */
    bus.ram[0xFFF7] = 0x00;
    cpu_set_firq(&cpu, true);
    cpu_step(&cpu);
    TESTEX("FIRQ taken: PC loaded from vector", cpu.pc == 0x0300);
    TESTEX("FIRQ masks both I and F", (cpu.cc & (CC_I | CC_F)) == (CC_I | CC_F));
    TESTEX("FIRQ does not set E flag", !(cpu.cc & CC_E));

    COMMENT("NMI when armed...");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = CC_I | CC_F; /* even with masks, NMI fires */
    cpu.pc = 0x100;
    cpu.s = 0x8000;
    cpu.nmi_armed = true;
    bus.ram[0xFFFC] = 0x04; /* NMI vector = $0400 */
    bus.ram[0xFFFD] = 0x00;
    cpu_trigger_nmi(&cpu);
    cpu_step(&cpu);
    TESTEX("NMI taken: PC loaded from vector", cpu.pc == 0x0400);

    SUITE("MUL instruction");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = 0;
    cpu.a = 0x0A; /* 10 */
    cpu.b = 0x14; /* 20 */
    bus.ram[0] = 0x3D; /* MUL */
    cpu.pc = 0;
    cpu_step(&cpu);
    TESTEX("10 * 20 = 200", CPU_D(&cpu) == 200);

    SUITE("Scroll loop (LDD offset,X / STD ,X++ / CMPX / BLT)");

    /*
     * Replicate adv.bin scroll routine:
     *   PSHS A,B,X           ; 34 16
     *   LDX  #$0400          ; 8E 04 00
     *   LDD  32,X            ; EC 88 20
     *   STD  ,X++            ; ED 81
     *   CMPX #$05E0          ; 8C 05 E0
     *   BLT  loop            ; 2D F6
     *   STX  $471A           ; BF 47 1A (cursor pos)
     *   LDD  #$6060          ; CC 60 60
     * fill: STD  ,X++        ; ED 81
     *   CMPX #$05FF          ; 8C 05 FF
     *   BLT  fill            ; 2D F9
     *   PULS A,B,X,PC        ; 35 96
     */
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = CC_I | CC_F;

    /* Fill screen: row 0 = 'A' (0x41), row 1 = 'B' (0x42), rest = 'C' */
    for (int i = 0; i < 512; i++)
        bus.ram[0x0400 + i] = 0x43; /* 'C' */
    for (int i = 0; i < 32; i++) {
        bus.ram[0x0400 + i] = 0x41; /* row 0 = 'A' */
        bus.ram[0x0420 + i] = 0x42; /* row 1 = 'B' */
    }

    /* Set up stack with return address $2000 */
    cpu.s = 0x8000;
    bus.ram[0x2000] = 0x12; /* NOP at return point */

    /* Write scroll code at $1000 */
    uint16_t p = 0x1000;
    /* JSR $1010 (call scroll subroutine) */
    bus.ram[p++] = 0xBD; bus.ram[p++] = 0x10; bus.ram[p++] = 0x10;
    /* NOP landing pad at $1003 */
    bus.ram[p++] = 0x12;

    /* Scroll subroutine at $1010 */
    p = 0x1010;
    bus.ram[p++] = 0x34; bus.ram[p++] = 0x16;       /* PSHS A,B,X */
    bus.ram[p++] = 0x8E; bus.ram[p++] = 0x04; bus.ram[p++] = 0x00; /* LDX #$0400 */
    /* copy loop at $1015 */
    bus.ram[p++] = 0xEC; bus.ram[p++] = 0x88; bus.ram[p++] = 0x20; /* LDD 32,X */
    bus.ram[p++] = 0xED; bus.ram[p++] = 0x81;       /* STD ,X++ */
    bus.ram[p++] = 0x8C; bus.ram[p++] = 0x05; bus.ram[p++] = 0xE0; /* CMPX #$05E0 */
    bus.ram[p++] = 0x2D; bus.ram[p++] = 0xF6;       /* BLT $1015 */
    /* save cursor, fill last line */
    bus.ram[p++] = 0xBF; bus.ram[p++] = 0x47; bus.ram[p++] = 0x1A; /* STX $471A */
    bus.ram[p++] = 0xCC; bus.ram[p++] = 0x60; bus.ram[p++] = 0x60; /* LDD #$6060 */
    /* fill loop target = $1028 (STD ,X++) */
    bus.ram[p++] = 0xED; bus.ram[p++] = 0x81;       /* STD ,X++ */
    bus.ram[p++] = 0x8C; bus.ram[p++] = 0x05; bus.ram[p++] = 0xFF; /* CMPX #$05FF */
    bus.ram[p++] = 0x2D; bus.ram[p++] = 0xF9;       /* BLT $1028 */
    bus.ram[p++] = 0x35; bus.ram[p++] = 0x96;       /* PULS A,B,X,PC */

    cpu.pc = 0x1000;
    /* Run until we reach $1003 (return from JSR) or too many steps */
    int steps = 0;
    while (cpu.pc != 0x1003 && steps < 100000) {
        cpu_step(&cpu);
        steps++;
    }

    TESTEX("Scroll returns to caller", cpu.pc == 0x1003);
    TESTEX("Row 0 now has old row 1 data (B)", bus.ram[0x0400] == 0x42);
    TESTEX("Row 1 now has old row 2 data (C)", bus.ram[0x0420] == 0x43);
    TESTEX("Last row filled with spaces ($60)", bus.ram[0x05E0] == 0x60);
    TESTEX("Last byte of screen is space ($60)", bus.ram[0x05FF] == 0x60);
    TESTEX("Cursor at $05E0", bus_read16(&bus, 0x471A) == 0x05E0);

    /* Minimal STD ,X++ test */
    SUITE("STD ,X++ isolated");
    bus_init(&bus);
    cpu_init(&cpu, &bus);
    cpu.cc = CC_I | CC_F;
    
    /* LDD #$6060; STD ,X++; NOP */
    bus.ram[0x1000] = 0xCC; bus.ram[0x1001] = 0x60; bus.ram[0x1002] = 0x60; /* LDD #$6060 */
    bus.ram[0x1003] = 0xED; bus.ram[0x1004] = 0x81;                         /* STD ,X++ */
    bus.ram[0x1005] = 0x12;                                                  /* NOP */
    
    cpu.pc = 0x1000;
    cpu.x = 0x0400;
    cpu_step(&cpu); /* LDD */
    cpu_step(&cpu); /* STD ,X++ */
    TESTEX("STD wrote A to [X]", bus.ram[0x0400] == 0x60);
    TESTEX("STD wrote B to [X+1]", bus.ram[0x0401] == 0x60);
    TESTEX("X incremented by 2", cpu.x == 0x0402);

    SUITE("Cycle counting and waiting");
    {
        bus_t b;
        cpu_t c;
        bus_init(&b);
        cpu_init(&c, &b);
        c.pc = 0x1000;
        bus_write8(&b, 0x1000, 0x10); /* LDY #$1234 */
        bus_write8(&b, 0x1001, 0x8E);
        bus_write16(&b, 0x1002, 0x1234);
        cpu_step(&c);
        TESTEX("Page 2 instructions add to the cycle count", c.cycles == 4);

        bus_write16(&b, 0xFFF8, 0x3000); /* IRQ vector */
        bus_write8(&b, 0x2000, 0x3C);    /* CWAI #$FF */
        bus_write8(&b, 0x2001, 0xFF);
        c.pc = 0x2000;
        c.s = 0x4000;
        c.cc = CC_I | CC_F;
        cpu_step(&c);
        cpu_set_irq(&c, true);
        cpu_step(&c);
        TESTEX("CWAI ignores a masked interrupt", c.pc == 0x2002 && c.wait_irq);
        c.cc &= (uint8_t)~CC_I;
        cpu_step(&c);
        TESTEX("CWAI takes an unmasked interrupt", c.pc == 0x3000);
        TESTEX("CWAI pushes the registers once", c.s == 0x4000 - 12);

        bus_write8(&b, 0x2000, 0x13);    /* SYNC */
        bus_write8(&b, 0x2001, 0x12);    /* NOP */
        c.pc = 0x2000;
        c.cc = CC_I | CC_F;
        cpu_set_irq(&c, false);
        cpu_step(&c);
        cpu_step(&c);
        TESTEX("SYNC waits", c.pc == 0x2001);
        cpu_set_irq(&c, true);
        cpu_step(&c);
        TESTEX("SYNC continues on a masked interrupt", c.pc == 0x2002);
    }

    SUITE("Signed numbers");
    {
        static const struct { uint8_t opcode; const char *name; } branches[4] = {
            { 0x2C, "BGE" }, { 0x2D, "BLT" }, { 0x2E, "BGT" }, { 0x2F, "BLE" }
        };
        bool ok = true;
        bus_init(&bus);
        cpu_init(&cpu, &bus);
        bus.ram[0x1000] = 0x81; /* CMPA */
        bus.ram[0x1003] = 0x10;
        for (int n = 0; n < 0x40000; n++) {
            int8_t a = (int8_t)n;
            int8_t b = (int8_t)(n >> 8);
            int which = n >> 16;
            bool expected = which == 0 ? a >= b : which == 1 ? a < b : which == 2 ? a > b : a <= b;
            cpu.a = (uint8_t)a;
            bus.ram[0x1001] = (uint8_t)b;
            bus.ram[0x1002] = branches[which].opcode;
            cpu.pc = 0x1000;
            cpu_step(&cpu);
            cpu_step(&cpu);
            if (ok && cpu.pc != (expected ? 0x1014 : 0x1004)) {
                printf("\n  %d %s %d is wrong\n", a, branches[which].name, b);
                ok = false;
            }
        }
        TESTEX("BGE, BLT, BGT and BLE are right after every comparison", ok);

        bus.ram[0x1000] = 0x1D; /* SEX */
        cpu.pc = 0x1000;
        cpu.b = 0x80;
        cpu.cc = CC_V;
        cpu_step(&cpu);
        TESTEX("SEX leaves V alone", CPU_D(&cpu) == 0xFF80 && cpu.cc == (CC_N | CC_V));
    }
}

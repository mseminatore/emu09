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
}

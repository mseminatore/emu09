#ifndef CPU_H
#define CPU_H

#include <stdint.h>
#include <stdbool.h>

/* Condition code register bit positions */
#define CC_C  0x01  /* Carry */
#define CC_V  0x02  /* Overflow */
#define CC_Z  0x04  /* Zero */
#define CC_N  0x08  /* Negative */
#define CC_I  0x10  /* IRQ mask */
#define CC_H  0x20  /* Half carry */
#define CC_F  0x40  /* FIRQ mask */
#define CC_E  0x80  /* Entire state saved */

struct bus_t; /* forward declaration */

typedef struct {
    /* 8-bit accumulators */
    uint8_t a;
    uint8_t b;

    /* 16-bit registers */
    uint16_t x;
    uint16_t y;
    uint16_t u;   /* user stack pointer */
    uint16_t s;   /* system stack pointer */
    uint16_t pc;  /* program counter */

    /* 8-bit registers */
    uint8_t dp;   /* direct page register */
    uint8_t cc;   /* condition codes */

    /* internal state */
    bool halted;
    bool wait_irq;     /* CWAI/SYNC waiting */
    bool cwai;         /* true if waiting due to CWAI (regs pre-pushed) */
    uint64_t cycles;   /* total cycle count */

    /* interrupt lines (active when true) */
    bool irq_line;
    bool firq_line;
    bool nmi_pending;
    bool nmi_armed;    /* NMI only active after S is first loaded */

    struct bus_t *bus;  /* pointer to memory bus */
} cpu_t;

/* Combined D register access */
#define CPU_D(cpu)  ((uint16_t)((cpu)->a << 8) | (cpu)->b)
#define CPU_SET_D(cpu, val) do { \
    uint16_t _d = (val); \
    (cpu)->a = (uint8_t)(_d >> 8); \
    (cpu)->b = (uint8_t)(_d & 0xFF); \
} while(0)

/* CC flag helpers */
#define CC_SET(cpu, flag)    ((cpu)->cc |= (flag))
#define CC_CLR(cpu, flag)    ((cpu)->cc &= ~(flag))
#define CC_TST(cpu, flag)    ((cpu)->cc & (flag))
#define CC_PUT(cpu, flag, v) do { if(v) CC_SET(cpu,flag); else CC_CLR(cpu,flag); } while(0)

/* Register IDs for TFR/EXG/PSH/PUL */
enum {
    REG_D = 0, REG_X = 1, REG_Y = 2, REG_U = 3,
    REG_S = 4, REG_PC = 5,
    REG_A = 8, REG_B = 9, REG_CC = 10, REG_DP = 11
};

void cpu_init(cpu_t *cpu, struct bus_t *bus);
void cpu_reset(cpu_t *cpu);
int  cpu_step(cpu_t *cpu);  /* execute one instruction, return cycles */

/* External interrupt requests */
void cpu_set_irq(cpu_t *cpu, bool active);
void cpu_set_firq(cpu_t *cpu, bool active);
void cpu_trigger_nmi(cpu_t *cpu);

/* HALT line (active halts CPU until cleared — used by FDC DRQ) */
void cpu_set_halt(cpu_t *cpu, bool active);

#endif /* CPU_H */

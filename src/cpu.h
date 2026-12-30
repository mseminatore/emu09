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

/* 6309 mode register (MD) bits */
#define MD_NM 0x01  /* Native mode: faster, and interrupts save W too */
#define MD_FM 0x02  /* FIRQ saves the entire state, like IRQ */
#define MD_IL 0x40  /* Trapped an illegal instruction */
#define MD_DZ 0x80  /* Trapped a division by zero */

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

    /* Hitachi 6309 only */
    bool is_6309;  /* off: a Motorola 6809. cpu_init() turns it off. */
    uint8_t e;     /* W is E and F together; Q is D and W */
    uint8_t f;
    uint16_t v;
    uint8_t md;    /* mode register */
    bool repeating; /* in the middle of a TFM block copy; PC is still at the TFM */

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

/* 6309 W register: E is the high half */
#define CPU_W(cpu)  ((uint16_t)((cpu)->e << 8) | (cpu)->f)
#define CPU_SET_W(cpu, val) do { \
    uint16_t _w = (val); \
    (cpu)->e = (uint8_t)(_w >> 8); \
    (cpu)->f = (uint8_t)(_w & 0xFF); \
} while(0)

/* CC flag helpers */
#define CC_SET(cpu, flag)    ((cpu)->cc |= (flag))
#define CC_CLR(cpu, flag)    ((cpu)->cc &= ~(flag))
#define CC_TST(cpu, flag)    ((cpu)->cc & (flag))
#define CC_PUT(cpu, flag, v) do { if(v) CC_SET(cpu,flag); else CC_CLR(cpu,flag); } while(0)

/* Register IDs for TFR/EXG/PSH/PUL. W, V, E, F and zero are 6309 only. */
enum {
    REG_D = 0, REG_X = 1, REG_Y = 2, REG_U = 3,
    REG_S = 4, REG_PC = 5, REG_W = 6, REG_V = 7,
    REG_A = 8, REG_B = 9, REG_CC = 10, REG_DP = 11,
    REG_ZERO = 12, REG_ZERO2 = 13, REG_E = 14, REG_F = 15
};

void cpu_init(cpu_t *cpu, struct bus_t *bus);
void cpu_reset(cpu_t *cpu);
/* Execute one instruction and return its cycles. The 6309's TFM moves one byte
 * per call, so that interrupts can come in between. */
int  cpu_step(cpu_t *cpu);

/* External interrupt requests */
void cpu_set_irq(cpu_t *cpu, bool active);
void cpu_set_firq(cpu_t *cpu, bool active);
void cpu_trigger_nmi(cpu_t *cpu);

/* HALT line (active halts CPU until cleared — used by FDC DRQ) */
void cpu_set_halt(cpu_t *cpu, bool active);

#endif /* CPU_H */

#include <stdio.h>
#include <string.h>
#include "cpu.h"
#include "bus.h"

/* ---- helpers ---- */

static uint8_t fetch8(cpu_t *cpu) {
    uint8_t v = bus_read8(cpu->bus, cpu->pc);
    cpu->pc++;
    return v;
}

static uint16_t fetch16(cpu_t *cpu) {
    uint16_t v = bus_read16(cpu->bus, cpu->pc);
    cpu->pc += 2;
    return v;
}

static void push8(cpu_t *cpu, uint16_t *sp, uint8_t val) {
    (*sp)--;
    bus_write8(cpu->bus, *sp, val);
}

static void push16(cpu_t *cpu, uint16_t *sp, uint16_t val) {
    push8(cpu, sp, (uint8_t)(val & 0xFF));
    push8(cpu, sp, (uint8_t)(val >> 8));
}

static uint8_t pull8(cpu_t *cpu, uint16_t *sp) {
    uint8_t v = bus_read8(cpu->bus, *sp);
    (*sp)++;
    return v;
}

static uint16_t pull16(cpu_t *cpu, uint16_t *sp) {
    uint8_t hi = pull8(cpu, sp);
    uint8_t lo = pull8(cpu, sp);
    return (uint16_t)(hi << 8) | lo;
}

/* ---- NZ flags for 8/16-bit results ---- */

static void set_nz8(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_N, val & 0x80);
    CC_PUT(cpu, CC_Z, val == 0);
}

static void set_nz16(cpu_t *cpu, uint16_t val) {
    CC_PUT(cpu, CC_N, val & 0x8000);
    CC_PUT(cpu, CC_Z, val == 0);
}

/* ---- Addressing modes ---- */

/* Return effective address for direct mode */
static uint16_t ea_direct(cpu_t *cpu) {
    uint8_t off = fetch8(cpu);
    return (uint16_t)(cpu->dp << 8) | off;
}

/* Return effective address for extended mode */
static uint16_t ea_extended(cpu_t *cpu) {
    return fetch16(cpu);
}

/* Get pointer to index register by post-byte bits 5-6 */
static uint16_t *idx_reg(cpu_t *cpu, uint8_t pb) {
    switch ((pb >> 5) & 3) {
    case 0: return &cpu->x;
    case 1: return &cpu->y;
    case 2: return &cpu->u;
    case 3: return &cpu->s;
    }
    return &cpu->x; /* unreachable */
}

static bool is_native(const cpu_t *cpu) {
    return (cpu->md & MD_NM) != 0;
}

/* The 6309 uses some postbytes that make no sense with a normal index register
 * for indexing with W: ,W  n,W  ,W++ and ,--W, each also indirect */
static bool is_w_postbyte(uint8_t pb) {
    return (pb & 0x9F) == 0x8F || (pb & 0x9F) == 0x90;
}

static uint16_t ea_indexed_w(cpu_t *cpu, uint8_t pb, int *extra_cycles) {
    uint16_t ea = CPU_W(cpu);
    *extra_cycles = 1;
    switch ((pb >> 5) & 3) {
    case 0: *extra_cycles = 0; break;                                        /* ,W */
    case 1: ea = (uint16_t)(ea + fetch16(cpu)); *extra_cycles = 2; break;    /* n,W */
    case 2: CPU_SET_W(cpu, (uint16_t)(ea + 2)); break;                       /* ,W++ */
    case 3: ea = (uint16_t)(ea - 2); CPU_SET_W(cpu, ea); break;              /* ,--W */
    }
    if (pb & 0x10) {
        ea = bus_read16(cpu->bus, ea);
        *extra_cycles += 3;
    }
    return ea;
}

/* Return effective address for indexed mode, add extra cycles */
static uint16_t ea_indexed(cpu_t *cpu, int *extra_cycles) {
    uint8_t pb = fetch8(cpu);
    if (cpu->is_6309 && is_w_postbyte(pb))
        return ea_indexed_w(cpu, pb, extra_cycles);
    uint16_t *reg = idx_reg(cpu, pb);
    uint16_t ea = 0;
    *extra_cycles = 0;

    if (!(pb & 0x80)) {
        /* 5-bit offset, no indirection */
        int8_t off = (int8_t)(pb & 0x1F);
        if (off & 0x10) off = (int8_t)(off | 0xFFE0); /* sign extend */
        ea = (uint16_t)(*reg + off);
        *extra_cycles = 1;
    } else {
        bool indirect = (pb & 0x10) != 0;
        switch (pb & 0x0F) {
        case 0x00: /* ,R+ */
            ea = *reg; (*reg)++;
            *extra_cycles = 2;
            break;
        case 0x01: /* ,R++ */
            ea = *reg; (*reg) += 2;
            *extra_cycles = 3;
            break;
        case 0x02: /* ,-R */
            (*reg)--; ea = *reg;
            *extra_cycles = 2;
            break;
        case 0x03: /* ,--R */
            (*reg) -= 2; ea = *reg;
            *extra_cycles = 3;
            break;
        case 0x04: /* ,R (no offset) */
            ea = *reg;
            *extra_cycles = 0;
            break;
        case 0x05: /* B,R */
            ea = (uint16_t)(*reg + (int8_t)cpu->b);
            *extra_cycles = 1;
            break;
        case 0x06: /* A,R */
            ea = (uint16_t)(*reg + (int8_t)cpu->a);
            *extra_cycles = 1;
            break;
        case 0x07: /* E,R (6309) */
        case 0x0A: /* F,R (6309) */
        case 0x0E: /* W,R (6309) */
            if (cpu->is_6309) {
                int mode = pb & 0x0F;
                uint16_t off = mode == 0x07 ? (uint16_t)(int8_t)cpu->e
                             : mode == 0x0A ? (uint16_t)(int8_t)cpu->f : CPU_W(cpu);
                ea = (uint16_t)(*reg + off);
                *extra_cycles = 1;
            }
            break;
        case 0x08: /* 8-bit offset,R */
            ea = (uint16_t)(*reg + (int8_t)fetch8(cpu));
            *extra_cycles = 1;
            break;
        case 0x09: /* 16-bit offset,R */
            ea = (uint16_t)(*reg + (int16_t)fetch16(cpu));
            *extra_cycles = 4;
            break;
        case 0x0B: /* D,R */
            ea = (uint16_t)(*reg + (int16_t)CPU_D(cpu));
            *extra_cycles = 4;
            break;
        case 0x0C: /* 8-bit offset,PCR */
            { int8_t off = (int8_t)fetch8(cpu);
              ea = (uint16_t)(cpu->pc + off); }
            *extra_cycles = 1;
            break;
        case 0x0D: /* 16-bit offset,PCR */
            { int16_t off = (int16_t)fetch16(cpu);
              ea = (uint16_t)(cpu->pc + off); }
            *extra_cycles = 5;
            break;
        case 0x0F: /* extended indirect only */
            if (indirect) {
                ea = fetch16(cpu);
                /* indirect handled below */
                *extra_cycles = 5;
            }
            break;
        default:
            /* illegal indexed mode */
            break;
        }
        if (indirect && (pb & 0x0F) != 0x0F) {
            ea = bus_read16(cpu->bus, ea);
            *extra_cycles += 3;
        } else if (indirect && (pb & 0x0F) == 0x0F) {
            ea = bus_read16(cpu->bus, ea);
        }
        if (is_native(cpu)) {
            static const uint8_t saved[16] = { 1, 1, 1, 1, 0, 0, 0, 0, 0, 1, 0, 2, 0, 2, 0, 1 };
            *extra_cycles -= saved[pb & 0x0F];
        }
    }
    return ea;
}

/* ---- Register access by ID (for TFR/EXG) ---- */

static uint16_t get_reg(cpu_t *cpu, int id) {
    switch (id) {
    case REG_D:  return CPU_D(cpu);
    case REG_X:  return cpu->x;
    case REG_Y:  return cpu->y;
    case REG_U:  return cpu->u;
    case REG_S:  return cpu->s;
    case REG_PC: return cpu->pc;
    case REG_A:  return cpu->a;
    case REG_B:  return cpu->b;
    case REG_CC: return cpu->cc;
    case REG_DP: return cpu->dp;
    default:     return 0xFFFF; /* no such register on the 6809 */
    }
}

static void set_reg(cpu_t *cpu, int id, uint16_t val) {
    switch (id) {
    case REG_D:  CPU_SET_D(cpu, val); break;
    case REG_X:  cpu->x = val; break;
    case REG_Y:  cpu->y = val; break;
    case REG_U:  cpu->u = val; break;
    case REG_S:  cpu->s = val; break;
    case REG_PC: cpu->pc = val; break;
    case REG_A:  cpu->a = (uint8_t)val; break;
    case REG_B:  cpu->b = (uint8_t)val; break;
    case REG_CC: cpu->cc = (uint8_t)val; break;
    case REG_DP: cpu->dp = (uint8_t)val; break;
    }
}

/* ---- Push/Pull entire register set (for interrupts, PSH, PUL) ---- */

static int push_regs(cpu_t *cpu, uint16_t *sp, uint8_t post, bool is_s) {
    int cycles = 0;
    if (post & 0x80) { push16(cpu, sp, cpu->pc); cycles += 2; }
    if (post & 0x40) { push16(cpu, sp, is_s ? cpu->u : cpu->s); cycles += 2; }
    if (post & 0x20) { push16(cpu, sp, cpu->y); cycles += 2; }
    if (post & 0x10) { push16(cpu, sp, cpu->x); cycles += 2; }
    if (post & 0x08) { push8(cpu, sp, cpu->dp); cycles += 1; }
    if (post & 0x04) { push8(cpu, sp, cpu->b); cycles += 1; }
    if (post & 0x02) { push8(cpu, sp, cpu->a); cycles += 1; }
    if (post & 0x01) { push8(cpu, sp, cpu->cc); cycles += 1; }
    return cycles;
}

static int pull_regs(cpu_t *cpu, uint16_t *sp, uint8_t post, bool is_s) {
    int cycles = 0;
    if (post & 0x01) { cpu->cc = pull8(cpu, sp); cycles += 1; }
    if (post & 0x02) { cpu->a = pull8(cpu, sp); cycles += 1; }
    if (post & 0x04) { cpu->b = pull8(cpu, sp); cycles += 1; }
    if (post & 0x08) { cpu->dp = pull8(cpu, sp); cycles += 1; }
    if (post & 0x10) { cpu->x = pull16(cpu, sp); cycles += 2; }
    if (post & 0x20) { cpu->y = pull16(cpu, sp); cycles += 2; }
    if (post & 0x40) {
        if (is_s) cpu->u = pull16(cpu, sp);
        else      cpu->s = pull16(cpu, sp);
        cycles += 2;
    }
    if (post & 0x80) { cpu->pc = pull16(cpu, sp); cycles += 2; }
    return cycles;
}

/* Save and restore everything, as interrupts do. The caller sets CC. */
static void push_state(cpu_t *cpu) {
    push_regs(cpu, &cpu->s, 0xF8, true);
    if (is_native(cpu))
        push16(cpu, &cpu->s, CPU_W(cpu));
    push_regs(cpu, &cpu->s, 0x07, true);
}

/* All but CC, which RTI has already pulled */
static void pull_state(cpu_t *cpu) {
    pull_regs(cpu, &cpu->s, 0x06, true);
    if (is_native(cpu))
        CPU_SET_W(cpu, pull16(cpu, &cpu->s));
    pull_regs(cpu, &cpu->s, 0xF8, true);
}

/* ---- ALU operations (8-bit) ---- */

static uint8_t op_add8(cpu_t *cpu, uint8_t a, uint8_t b, bool carry_in) {
    uint8_t ci = carry_in ? (CC_TST(cpu, CC_C) ? 1 : 0) : 0;
    uint16_t r = (uint16_t)a + b + ci;
    CC_PUT(cpu, CC_C, r & 0x100);
    CC_PUT(cpu, CC_H, ((a ^ b ^ (uint8_t)r) & 0x10));
    uint8_t result = (uint8_t)r;
    CC_PUT(cpu, CC_V, ((a ^ b ^ 0x80) & (a ^ result)) & 0x80);
    set_nz8(cpu, result);
    return result;
}

static uint8_t op_sub8(cpu_t *cpu, uint8_t a, uint8_t b, bool carry_in) {
    uint8_t ci = carry_in ? (CC_TST(cpu, CC_C) ? 1 : 0) : 0;
    uint16_t r = (uint16_t)a - b - ci;
    CC_PUT(cpu, CC_C, r & 0x100);
    uint8_t result = (uint8_t)r;
    CC_PUT(cpu, CC_V, ((a ^ b) & (a ^ result)) & 0x80);
    set_nz8(cpu, result);
    return result;
}

static void op_cmp8(cpu_t *cpu, uint8_t a, uint8_t b) {
    op_sub8(cpu, a, b, false);
}

static uint8_t op_and(cpu_t *cpu, uint8_t a, uint8_t b) {
    uint8_t r = a & b;
    set_nz8(cpu, r);
    CC_CLR(cpu, CC_V);
    return r;
}

static uint8_t op_or(cpu_t *cpu, uint8_t a, uint8_t b) {
    uint8_t r = a | b;
    set_nz8(cpu, r);
    CC_CLR(cpu, CC_V);
    return r;
}

static uint8_t op_eor(cpu_t *cpu, uint8_t a, uint8_t b) {
    uint8_t r = a ^ b;
    set_nz8(cpu, r);
    CC_CLR(cpu, CC_V);
    return r;
}

static uint8_t op_ld8(cpu_t *cpu, uint8_t val) {
    set_nz8(cpu, val);
    CC_CLR(cpu, CC_V);
    return val;
}

static uint8_t op_neg(cpu_t *cpu, uint8_t val) {
    uint8_t r = (uint8_t)(~val + 1);
    CC_PUT(cpu, CC_C, r != 0);
    CC_PUT(cpu, CC_V, val == 0x80);
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_com(cpu_t *cpu, uint8_t val) {
    uint8_t r = ~val;
    set_nz8(cpu, r);
    CC_CLR(cpu, CC_V);
    CC_SET(cpu, CC_C);
    return r;
}

static uint8_t op_lsr(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_C, val & 0x01);
    uint8_t r = val >> 1;
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_ror(cpu_t *cpu, uint8_t val) {
    uint8_t c = CC_TST(cpu, CC_C) ? 0x80 : 0;
    CC_PUT(cpu, CC_C, val & 0x01);
    uint8_t r = (val >> 1) | c;
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_asr(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_C, val & 0x01);
    uint8_t r = (val >> 1) | (val & 0x80);
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_asl(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_C, val & 0x80);
    uint8_t r = (uint8_t)(val << 1);
    CC_PUT(cpu, CC_V, ((val ^ r) & 0x80));
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_rol(cpu_t *cpu, uint8_t val) {
    uint8_t c = CC_TST(cpu, CC_C) ? 1 : 0;
    CC_PUT(cpu, CC_C, val & 0x80);
    uint8_t r = (uint8_t)(val << 1) | c;
    CC_PUT(cpu, CC_V, ((val ^ r) & 0x80));
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_dec(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_V, val == 0x80);
    uint8_t r = val - 1;
    set_nz8(cpu, r);
    return r;
}

static uint8_t op_inc(cpu_t *cpu, uint8_t val) {
    CC_PUT(cpu, CC_V, val == 0x7F);
    uint8_t r = val + 1;
    set_nz8(cpu, r);
    return r;
}

static void op_tst(cpu_t *cpu, uint8_t val) {
    set_nz8(cpu, val);
    CC_CLR(cpu, CC_V);
}

static uint8_t op_clr(cpu_t *cpu) {
    CC_CLR(cpu, CC_N);
    CC_SET(cpu, CC_Z);
    CC_CLR(cpu, CC_V);
    CC_CLR(cpu, CC_C);
    return 0;
}

/* ---- ALU operations (16-bit) ---- */

static uint16_t op_adc16(cpu_t *cpu, uint16_t a, uint16_t b, bool carry) {
    uint32_t r = (uint32_t)a + b + carry;
    CC_PUT(cpu, CC_C, r & 0x10000);
    uint16_t result = (uint16_t)r;
    CC_PUT(cpu, CC_V, ((a ^ b ^ 0x8000) & (a ^ result)) & 0x8000);
    set_nz16(cpu, result);
    return result;
}

static uint16_t op_add16(cpu_t *cpu, uint16_t a, uint16_t b) {
    return op_adc16(cpu, a, b, false);
}

static uint16_t op_sbc16(cpu_t *cpu, uint16_t a, uint16_t b, bool borrow) {
    uint32_t r = (uint32_t)a - b - borrow;
    CC_PUT(cpu, CC_C, r & 0x10000);
    uint16_t result = (uint16_t)r;
    CC_PUT(cpu, CC_V, ((a ^ b) & (a ^ result)) & 0x8000);
    set_nz16(cpu, result);
    return result;
}

static uint16_t op_sub16(cpu_t *cpu, uint16_t a, uint16_t b) {
    return op_sbc16(cpu, a, b, false);
}

static void op_cmp16(cpu_t *cpu, uint16_t a, uint16_t b) {
    op_sub16(cpu, a, b);
}

static uint16_t op_ld16(cpu_t *cpu, uint16_t val) {
    set_nz16(cpu, val);
    CC_CLR(cpu, CC_V);
    return val;
}

/* ---- Branch condition helpers ---- */

static bool branch_cond(cpu_t *cpu, uint8_t cond) {
    bool taken;
    /* "Less than" for signed numbers: N and V differ */
    bool less = !CC_TST(cpu, CC_N) != !CC_TST(cpu, CC_V);
    switch (cond & 0x0F) {
    case 0x0: taken = true; break;                                       /* BRA */
    case 0x1: taken = false; break;                                      /* BRN */
    case 0x2: taken = !(CC_TST(cpu, CC_C) || CC_TST(cpu, CC_Z)); break; /* BHI */
    case 0x3: taken = (CC_TST(cpu, CC_C) || CC_TST(cpu, CC_Z)) != 0; break; /* BLS */
    case 0x4: taken = !CC_TST(cpu, CC_C); break;                        /* BCC/BHS */
    case 0x5: taken = CC_TST(cpu, CC_C) != 0; break;                    /* BCS/BLO */
    case 0x6: taken = !CC_TST(cpu, CC_Z); break;                        /* BNE */
    case 0x7: taken = CC_TST(cpu, CC_Z) != 0; break;                    /* BEQ */
    case 0x8: taken = !CC_TST(cpu, CC_V); break;                        /* BVC */
    case 0x9: taken = CC_TST(cpu, CC_V) != 0; break;                    /* BVS */
    case 0xA: taken = !CC_TST(cpu, CC_N); break;                        /* BPL */
    case 0xB: taken = CC_TST(cpu, CC_N) != 0; break;                    /* BMI */
    case 0xC: taken = !less; break;                                        /* BGE */
    case 0xD: taken = less; break;                                         /* BLT */
    case 0xE: taken = !CC_TST(cpu, CC_Z) && !less; break;               /* BGT */
    case 0xF: taken = CC_TST(cpu, CC_Z) || less; break;                 /* BLE */
    default: taken = false;
    }
    return taken;
}

/* ---- Effective address by addressing mode group ---- */

/* Read 8-bit operand for the standard ALU group.
   Mode is encoded by the opcode bits:
     0x_0 = immediate
     0x_1 = direct
     0x_2 = indexed
     0x_3 = extended
*/
typedef enum { MODE_IMM, MODE_DIR, MODE_IDX, MODE_EXT } addr_mode_t;

static uint16_t effective_addr(cpu_t *cpu, addr_mode_t mode, int *extra) {
    *extra = 0;
    switch (mode) {
    case MODE_DIR: return ea_direct(cpu);
    case MODE_IDX: return ea_indexed(cpu, extra);
    case MODE_EXT: return ea_extended(cpu);
    default:       return 0; /* immediate — handled separately */
    }
}

static uint16_t read_operand16(cpu_t *cpu, addr_mode_t mode, int *extra) {
    if (mode == MODE_IMM) {
        *extra = 0;
        return fetch16(cpu);
    }
    uint16_t ea = effective_addr(cpu, mode, extra);
    return bus_read16(cpu->bus, ea);
}

/* ---- Main execution ---- */

void cpu_init(cpu_t *cpu, struct bus_t *bus) {
    memset(cpu, 0, sizeof(*cpu));
    cpu->bus = bus;
    cpu->cc = CC_I | CC_F; /* interrupts masked on init */
}

void cpu_reset(cpu_t *cpu) {
    cpu->dp = 0;
    cpu->md = 0;
    cpu->repeating = false;
    cpu->cc = CC_I | CC_F;
    cpu->halted = false;
    cpu->wait_irq = false;
    cpu->cwai = false;
    cpu->irq_line = false;
    cpu->firq_line = false;
    cpu->nmi_pending = false;
    cpu->nmi_armed = false;
    cpu->pc = bus_read16(cpu->bus, 0xFFFE);
}

void cpu_set_irq(cpu_t *cpu, bool active) {
    cpu->irq_line = active;
}

void cpu_set_firq(cpu_t *cpu, bool active) {
    cpu->firq_line = active;
}

void cpu_trigger_nmi(cpu_t *cpu) {
    if (cpu->nmi_armed)
        cpu->nmi_pending = true;
}

void cpu_set_halt(cpu_t *cpu, bool active) {
    cpu->halted = active;
}

static int handle_interrupts(cpu_t *cpu) {
    int native_cycles = is_native(cpu) ? 3 : 0;

    /* NMI — highest priority, edge-triggered */
    if (cpu->nmi_pending) {
        cpu->nmi_pending = false;
        if (!cpu->cwai) {
            CC_SET(cpu, CC_E);
            push_state(cpu);
        }
        cpu->cwai = false;
        CC_SET(cpu, CC_I);
        CC_SET(cpu, CC_F);
        cpu->pc = bus_read16(cpu->bus, 0xFFFC);
        return 19 + native_cycles;
    }

    /* FIRQ — level-triggered */
    if (cpu->firq_line && !CC_TST(cpu, CC_F)) {
        bool entire = (cpu->md & MD_FM) != 0; /* 6309 only */
        if (!cpu->cwai && entire) {
            CC_SET(cpu, CC_E);
            push_state(cpu);
        } else if (!cpu->cwai) {
            CC_CLR(cpu, CC_E);
            push16(cpu, &cpu->s, cpu->pc);
            push8(cpu, &cpu->s, cpu->cc);
        }
        cpu->cwai = false;
        CC_SET(cpu, CC_I);
        CC_SET(cpu, CC_F);
        cpu->pc = bus_read16(cpu->bus, 0xFFF6);
        return (entire ? 19 : 10) + native_cycles;
    }

    /* IRQ — level-triggered */
    if (cpu->irq_line && !CC_TST(cpu, CC_I)) {
        if (!cpu->cwai) {
            CC_SET(cpu, CC_E);
            push_state(cpu);
        }
        cpu->cwai = false;
        CC_SET(cpu, CC_I);
        cpu->pc = bus_read16(cpu->bus, 0xFFF8);
        return 19 + native_cycles;
    }

    return 0;
}

/* Whether SYNC/CWAI should stop waiting. SYNC resumes on any interrupt line,
 * masked or not; CWAI only on an interrupt that will be taken. */
static bool wait_is_over(const cpu_t *cpu) {
    if (cpu->nmi_pending)
        return true;
    if (cpu->cwai)
        return (cpu->firq_line && !CC_TST(cpu, CC_F)) ||
               (cpu->irq_line && !CC_TST(cpu, CC_I));
    return cpu->firq_line || cpu->irq_line;
}

/* Execute an instruction that the 6809 has, and return its cycle count on the
 * 6809, or 0 if there is no such instruction. The opcode has been fetched;
 * prefix is $10, $11 or 0. */
static int execute_6809(cpu_t *cpu, uint8_t prefix, uint8_t opcode) {
    int cycles = 0;
    int extra = 0;
    addr_mode_t mode;
    uint16_t ea;
    uint16_t tmp16;
    uint8_t post;

    /* Page 2 prefix ($10) */
    if (prefix == 0x10) {
        /* Long branches: $102x */
        if ((opcode & 0xF0) == 0x20) {
            int16_t off = (int16_t)fetch16(cpu);
            cycles = 5;
            if (opcode == 0x21) { /* LBRN */
                cycles = 5;
            } else {
                if (branch_cond(cpu, opcode)) {
                    cpu->pc = (uint16_t)(cpu->pc + off);
                    cycles = is_native(cpu) ? 5 : 6;
                }
            }
            return cycles;
        }

        switch (opcode) {
        /* CMPD */
        case 0x83: mode = MODE_IMM; goto do_cmpd;
        case 0x93: mode = MODE_DIR; goto do_cmpd;
        case 0xA3: mode = MODE_IDX; goto do_cmpd;
        case 0xB3: mode = MODE_EXT;
        do_cmpd:
            tmp16 = read_operand16(cpu, mode, &extra);
            op_cmp16(cpu, CPU_D(cpu), tmp16);
            cycles = (mode == MODE_IMM ? 5 : (mode == MODE_DIR ? 7 : (mode == MODE_IDX ? 7 + extra : 8)));
            return cycles;

        /* CMPY */
        case 0x8C: mode = MODE_IMM; goto do_cmpy;
        case 0x9C: mode = MODE_DIR; goto do_cmpy;
        case 0xAC: mode = MODE_IDX; goto do_cmpy;
        case 0xBC: mode = MODE_EXT;
        do_cmpy:
            tmp16 = read_operand16(cpu, mode, &extra);
            op_cmp16(cpu, cpu->y, tmp16);
            cycles = (mode == MODE_IMM ? 5 : (mode == MODE_DIR ? 7 : (mode == MODE_IDX ? 7 + extra : 8)));
            return cycles;

        /* LDY */
        case 0x8E: mode = MODE_IMM; goto do_ldy;
        case 0x9E: mode = MODE_DIR; goto do_ldy;
        case 0xAE: mode = MODE_IDX; goto do_ldy;
        case 0xBE: mode = MODE_EXT;
        do_ldy:
            cpu->y = op_ld16(cpu, read_operand16(cpu, mode, &extra));
            cycles = (mode == MODE_IMM ? 4 : (mode == MODE_DIR ? 6 : (mode == MODE_IDX ? 6 + extra : 7)));
            return cycles;

        /* STY */
        case 0x9F: mode = MODE_DIR; goto do_sty;
        case 0xAF: mode = MODE_IDX; goto do_sty;
        case 0xBF: mode = MODE_EXT;
        do_sty:
            ea = effective_addr(cpu, mode, &extra);
            bus_write16(cpu->bus, ea, cpu->y);
            set_nz16(cpu, cpu->y);
            CC_CLR(cpu, CC_V);
            cycles = (mode == MODE_DIR ? 6 : (mode == MODE_IDX ? 6 + extra : 7));
            return cycles;

        /* LDS */
        case 0xCE: mode = MODE_IMM; goto do_lds;
        case 0xDE: mode = MODE_DIR; goto do_lds;
        case 0xEE: mode = MODE_IDX; goto do_lds;
        case 0xFE: mode = MODE_EXT;
        do_lds:
            cpu->s = op_ld16(cpu, read_operand16(cpu, mode, &extra));
            cpu->nmi_armed = true;
            cycles = (mode == MODE_IMM ? 4 : (mode == MODE_DIR ? 6 : (mode == MODE_IDX ? 6 + extra : 7)));
            return cycles;

        /* STS */
        case 0xDF: mode = MODE_DIR; goto do_sts;
        case 0xEF: mode = MODE_IDX; goto do_sts;
        case 0xFF: mode = MODE_EXT;
        do_sts:
            ea = effective_addr(cpu, mode, &extra);
            bus_write16(cpu->bus, ea, cpu->s);
            set_nz16(cpu, cpu->s);
            CC_CLR(cpu, CC_V);
            cycles = (mode == MODE_DIR ? 6 : (mode == MODE_IDX ? 6 + extra : 7));
            return cycles;

        /* SWI2 */
        case 0x3F:
            CC_SET(cpu, CC_E);
            push_state(cpu);
            cpu->pc = bus_read16(cpu->bus, 0xFFF4);
            cycles = is_native(cpu) ? 22 : 20;
            return cycles;

        default:
            return 0;
        }
    }

    /* Page 3 prefix ($11) */
    if (prefix == 0x11) {
        switch (opcode) {
        /* CMPU */
        case 0x83: mode = MODE_IMM; goto do_cmpu;
        case 0x93: mode = MODE_DIR; goto do_cmpu;
        case 0xA3: mode = MODE_IDX; goto do_cmpu;
        case 0xB3: mode = MODE_EXT;
        do_cmpu:
            tmp16 = read_operand16(cpu, mode, &extra);
            op_cmp16(cpu, cpu->u, tmp16);
            cycles = (mode == MODE_IMM ? 5 : (mode == MODE_DIR ? 7 : (mode == MODE_IDX ? 7 + extra : 8)));
            return cycles;

        /* CMPS */
        case 0x8C: mode = MODE_IMM; goto do_cmps;
        case 0x9C: mode = MODE_DIR; goto do_cmps;
        case 0xAC: mode = MODE_IDX; goto do_cmps;
        case 0xBC: mode = MODE_EXT;
        do_cmps:
            tmp16 = read_operand16(cpu, mode, &extra);
            op_cmp16(cpu, cpu->s, tmp16);
            cycles = (mode == MODE_IMM ? 5 : (mode == MODE_DIR ? 7 : (mode == MODE_IDX ? 7 + extra : 8)));
            return cycles;

        /* SWI3 */
        case 0x3F:
            CC_SET(cpu, CC_E);
            push_state(cpu);
            cpu->pc = bus_read16(cpu->bus, 0xFFF2);
            cycles = is_native(cpu) ? 22 : 20;
            return cycles;

        default:
            return 0;
        }
    }

    /* ---- Main (page 0) opcodes ---- */

    switch (opcode) {

    /* ===== 0x00-0x0F: Direct mode unary ops ===== */
    case 0x00: /* NEG direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_neg(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x03: /* COM direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_com(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x04: /* LSR direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_lsr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x06: /* ROR direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_ror(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x07: /* ASR direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_asr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x08: /* ASL/LSL direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_asl(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x09: /* ROL direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_rol(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x0A: /* DEC direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_dec(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x0C: /* INC direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_inc(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6; break;
    case 0x0D: /* TST direct */
        ea = ea_direct(cpu);
        op_tst(cpu, bus_read8(cpu->bus, ea));
        cycles = 6; break;
    case 0x0E: /* JMP direct */
        cpu->pc = ea_direct(cpu);
        cycles = 3; break;
    case 0x0F: /* CLR direct */
        ea = ea_direct(cpu);
        bus_write8(cpu->bus, ea, op_clr(cpu));
        cycles = 6; break;

    /* ===== 0x10-0x1F: misc (page prefixes handled above) ===== */
    case 0x12: /* NOP */
        cycles = 2; break;
    case 0x13: /* SYNC */
        cpu->wait_irq = true;
        cycles = 4; break;
    case 0x16: /* LBRA */
        { int16_t off = (int16_t)fetch16(cpu);
          cpu->pc = (uint16_t)(cpu->pc + off); }
        cycles = 5; break;
    case 0x17: /* LBSR */
        { int16_t off = (int16_t)fetch16(cpu);
          push16(cpu, &cpu->s, cpu->pc);
          cpu->pc = (uint16_t)(cpu->pc + off); }
        cycles = 9; break;
    case 0x19: /* DAA */
        {
            uint16_t t = cpu->a;
            if ((cpu->a & 0x0F) > 9 || CC_TST(cpu, CC_H))
                t += 6;
            if ((t & 0x1F0) > 0x90 || CC_TST(cpu, CC_C))
                t += 0x60;
            CC_PUT(cpu, CC_C, CC_TST(cpu, CC_C) || (t & 0x100));
            cpu->a = (uint8_t)t;
            set_nz8(cpu, cpu->a);
            /* Officially undefined; this is what real chips do */
            CC_PUT(cpu, CC_V, !CC_TST(cpu, CC_C) != !(cpu->a & 0x80));
        }
        cycles = 2; break;
    case 0x1A: /* ORCC */
        cpu->cc |= fetch8(cpu);
        cycles = 3; break;
    case 0x1C: /* ANDCC */
        cpu->cc &= fetch8(cpu);
        cycles = 3; break;
    case 0x1D: /* SEX */
        cpu->a = (cpu->b & 0x80) ? 0xFF : 0x00;
        set_nz16(cpu, CPU_D(cpu));
        cycles = 2; break;
    case 0x1E: /* EXG */
        post = fetch8(cpu);
        { int r1 = (post >> 4) & 0x0F;
          int r2 = post & 0x0F;
          uint16_t v1 = get_reg(cpu, r1);
          uint16_t v2 = get_reg(cpu, r2);
          set_reg(cpu, r1, v2);
          set_reg(cpu, r2, v1); }
        cycles = 8; break;
    case 0x1F: /* TFR */
        post = fetch8(cpu);
        { int r1 = (post >> 4) & 0x0F;
          int r2 = post & 0x0F;
          set_reg(cpu, r2, get_reg(cpu, r1)); }
        cycles = 6; break;

    /* ===== 0x20-0x2F: Short branches ===== */
    case 0x20: case 0x21: case 0x22: case 0x23:
    case 0x24: case 0x25: case 0x26: case 0x27:
    case 0x28: case 0x29: case 0x2A: case 0x2B:
    case 0x2C: case 0x2D: case 0x2E: case 0x2F:
        { int8_t off = (int8_t)fetch8(cpu);
          cycles = 3;
          if (branch_cond(cpu, opcode))
              cpu->pc = (uint16_t)(cpu->pc + off); }
        break;

    /* ===== 0x30-0x3F: LEA, PSH, PUL, RTS, SWI, etc. ===== */
    case 0x30: /* LEAX */
        cpu->x = ea_indexed(cpu, &extra);
        CC_PUT(cpu, CC_Z, cpu->x == 0);
        cycles = 4 + extra; break;
    case 0x31: /* LEAY */
        cpu->y = ea_indexed(cpu, &extra);
        CC_PUT(cpu, CC_Z, cpu->y == 0);
        cycles = 4 + extra; break;
    case 0x32: /* LEAS */
        cpu->s = ea_indexed(cpu, &extra);
        cycles = 4 + extra; break;
    case 0x33: /* LEAU */
        cpu->u = ea_indexed(cpu, &extra);
        cycles = 4 + extra; break;
    case 0x34: /* PSHS */
        post = fetch8(cpu);
        cycles = 5 + push_regs(cpu, &cpu->s, post, true);
        break;
    case 0x35: /* PULS */
        post = fetch8(cpu);
        cycles = 5 + pull_regs(cpu, &cpu->s, post, true);
        break;
    case 0x36: /* PSHU */
        post = fetch8(cpu);
        cycles = 5 + push_regs(cpu, &cpu->u, post, false);
        break;
    case 0x37: /* PULU */
        post = fetch8(cpu);
        cycles = 5 + pull_regs(cpu, &cpu->u, post, false);
        break;
    case 0x39: /* RTS */
        cpu->pc = pull16(cpu, &cpu->s);
        cycles = 5; break;
    case 0x3A: /* ABX */
        cpu->x = (uint16_t)(cpu->x + cpu->b);
        cycles = 3; break;
    case 0x3B: /* RTI */
        { cpu->cc = pull8(cpu, &cpu->s);
          cycles = 6;
          if (CC_TST(cpu, CC_E)) {
              cycles = is_native(cpu) ? 17 : 15;
              pull_state(cpu);
          } else {
              cpu->pc = pull16(cpu, &cpu->s);
          }
        }
        break;
    case 0x3C: /* CWAI */
        cpu->cc &= fetch8(cpu);
        CC_SET(cpu, CC_E);
        push_state(cpu);
        cpu->cwai = true;
        cpu->wait_irq = true;
        cycles = is_native(cpu) ? 22 : 20; break;
    case 0x3D: /* MUL */
        { uint16_t result = (uint16_t)cpu->a * cpu->b;
          CPU_SET_D(cpu, result);
          CC_PUT(cpu, CC_Z, result == 0);
          CC_PUT(cpu, CC_C, cpu->b & 0x80); }
        cycles = 11; break;
    case 0x3F: /* SWI */
        CC_SET(cpu, CC_E);
        push_state(cpu);
        CC_SET(cpu, CC_I);
        CC_SET(cpu, CC_F);
        cpu->pc = bus_read16(cpu->bus, 0xFFFA);
        cycles = is_native(cpu) ? 21 : 19; break;

    /* ===== 0x40-0x4F: Inherent A ===== */
    case 0x40: cpu->a = op_neg(cpu, cpu->a); cycles = 2; break;
    case 0x43: cpu->a = op_com(cpu, cpu->a); cycles = 2; break;
    case 0x44: cpu->a = op_lsr(cpu, cpu->a); cycles = 2; break;
    case 0x46: cpu->a = op_ror(cpu, cpu->a); cycles = 2; break;
    case 0x47: cpu->a = op_asr(cpu, cpu->a); cycles = 2; break;
    case 0x48: cpu->a = op_asl(cpu, cpu->a); cycles = 2; break;
    case 0x49: cpu->a = op_rol(cpu, cpu->a); cycles = 2; break;
    case 0x4A: cpu->a = op_dec(cpu, cpu->a); cycles = 2; break;
    case 0x4C: cpu->a = op_inc(cpu, cpu->a); cycles = 2; break;
    case 0x4D: op_tst(cpu, cpu->a); cycles = 2; break;
    case 0x4F: cpu->a = op_clr(cpu); cycles = 2; break;

    /* ===== 0x50-0x5F: Inherent B ===== */
    case 0x50: cpu->b = op_neg(cpu, cpu->b); cycles = 2; break;
    case 0x53: cpu->b = op_com(cpu, cpu->b); cycles = 2; break;
    case 0x54: cpu->b = op_lsr(cpu, cpu->b); cycles = 2; break;
    case 0x56: cpu->b = op_ror(cpu, cpu->b); cycles = 2; break;
    case 0x57: cpu->b = op_asr(cpu, cpu->b); cycles = 2; break;
    case 0x58: cpu->b = op_asl(cpu, cpu->b); cycles = 2; break;
    case 0x59: cpu->b = op_rol(cpu, cpu->b); cycles = 2; break;
    case 0x5A: cpu->b = op_dec(cpu, cpu->b); cycles = 2; break;
    case 0x5C: cpu->b = op_inc(cpu, cpu->b); cycles = 2; break;
    case 0x5D: op_tst(cpu, cpu->b); cycles = 2; break;
    case 0x5F: cpu->b = op_clr(cpu); cycles = 2; break;

    /* ===== 0x60-0x6F: Indexed unary ops ===== */
    case 0x60: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_neg(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x63: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_com(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x64: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_lsr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x66: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_ror(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x67: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_asr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x68: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_asl(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x69: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_rol(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x6A: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_dec(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x6C: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_inc(cpu, bus_read8(cpu->bus, ea)));
        cycles = 6 + extra; break;
    case 0x6D: ea = ea_indexed(cpu, &extra);
        op_tst(cpu, bus_read8(cpu->bus, ea));
        cycles = 6 + extra; break;
    case 0x6E: /* JMP indexed */
        cpu->pc = ea_indexed(cpu, &extra);
        cycles = 3 + extra; break;
    case 0x6F: ea = ea_indexed(cpu, &extra);
        bus_write8(cpu->bus, ea, op_clr(cpu));
        cycles = 6 + extra; break;

    /* ===== 0x70-0x7F: Extended unary ops ===== */
    case 0x70: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_neg(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x73: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_com(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x74: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_lsr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x76: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_ror(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x77: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_asr(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x78: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_asl(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x79: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_rol(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x7A: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_dec(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x7C: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_inc(cpu, bus_read8(cpu->bus, ea)));
        cycles = 7; break;
    case 0x7D: ea = ea_extended(cpu);
        op_tst(cpu, bus_read8(cpu->bus, ea));
        cycles = 7; break;
    case 0x7E: /* JMP extended */
        cpu->pc = ea_extended(cpu);
        cycles = 4; break;
    case 0x7F: ea = ea_extended(cpu);
        bus_write8(cpu->bus, ea, op_clr(cpu));
        cycles = 7; break;

    /* ===== 0x80-0xBF: 8-bit ALU with A ===== */
    /* SUBA */
    case 0x80: cpu->a = op_sub8(cpu, cpu->a, fetch8(cpu), false); cycles = 2; break;
    case 0x90: ea = ea_direct(cpu); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 4; break;
    case 0xA0: ea = ea_indexed(cpu, &extra); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 4 + extra; break;
    case 0xB0: ea = ea_extended(cpu); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 5; break;
    /* CMPA */
    case 0x81: op_cmp8(cpu, cpu->a, fetch8(cpu)); cycles = 2; break;
    case 0x91: ea = ea_direct(cpu); op_cmp8(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xA1: ea = ea_indexed(cpu, &extra); op_cmp8(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xB1: ea = ea_extended(cpu); op_cmp8(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* SBCA */
    case 0x82: cpu->a = op_sub8(cpu, cpu->a, fetch8(cpu), true); cycles = 2; break;
    case 0x92: ea = ea_direct(cpu); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 4; break;
    case 0xA2: ea = ea_indexed(cpu, &extra); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 4 + extra; break;
    case 0xB2: ea = ea_extended(cpu); cpu->a = op_sub8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 5; break;
    /* SUBD */
    case 0x83: tmp16 = fetch16(cpu); CPU_SET_D(cpu, op_sub16(cpu, CPU_D(cpu), tmp16)); cycles = 4; break;
    case 0x93: ea = ea_direct(cpu); CPU_SET_D(cpu, op_sub16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 6; break;
    case 0xA3: ea = ea_indexed(cpu, &extra); CPU_SET_D(cpu, op_sub16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 6 + extra; break;
    case 0xB3: ea = ea_extended(cpu); CPU_SET_D(cpu, op_sub16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 7; break;
    /* ANDA */
    case 0x84: cpu->a = op_and(cpu, cpu->a, fetch8(cpu)); cycles = 2; break;
    case 0x94: ea = ea_direct(cpu); cpu->a = op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xA4: ea = ea_indexed(cpu, &extra); cpu->a = op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xB4: ea = ea_extended(cpu); cpu->a = op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* BITA */
    case 0x85: op_and(cpu, cpu->a, fetch8(cpu)); cycles = 2; break;
    case 0x95: ea = ea_direct(cpu); op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xA5: ea = ea_indexed(cpu, &extra); op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xB5: ea = ea_extended(cpu); op_and(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* LDA */
    case 0x86: cpu->a = op_ld8(cpu, fetch8(cpu)); cycles = 2; break;
    case 0x96: ea = ea_direct(cpu); cpu->a = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xA6: ea = ea_indexed(cpu, &extra); cpu->a = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xB6: ea = ea_extended(cpu); cpu->a = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* STA */
    case 0x97: ea = ea_direct(cpu); bus_write8(cpu->bus, ea, cpu->a); set_nz8(cpu, cpu->a); CC_CLR(cpu, CC_V); cycles = 4; break;
    case 0xA7: ea = ea_indexed(cpu, &extra); bus_write8(cpu->bus, ea, cpu->a); set_nz8(cpu, cpu->a); CC_CLR(cpu, CC_V); cycles = 4 + extra; break;
    case 0xB7: ea = ea_extended(cpu); bus_write8(cpu->bus, ea, cpu->a); set_nz8(cpu, cpu->a); CC_CLR(cpu, CC_V); cycles = 5; break;
    /* EORA */
    case 0x88: cpu->a = op_eor(cpu, cpu->a, fetch8(cpu)); cycles = 2; break;
    case 0x98: ea = ea_direct(cpu); cpu->a = op_eor(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xA8: ea = ea_indexed(cpu, &extra); cpu->a = op_eor(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xB8: ea = ea_extended(cpu); cpu->a = op_eor(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* ADCA */
    case 0x89: cpu->a = op_add8(cpu, cpu->a, fetch8(cpu), true); cycles = 2; break;
    case 0x99: ea = ea_direct(cpu); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 4; break;
    case 0xA9: ea = ea_indexed(cpu, &extra); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 4 + extra; break;
    case 0xB9: ea = ea_extended(cpu); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), true); cycles = 5; break;
    /* ORA */
    case 0x8A: cpu->a = op_or(cpu, cpu->a, fetch8(cpu)); cycles = 2; break;
    case 0x9A: ea = ea_direct(cpu); cpu->a = op_or(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xAA: ea = ea_indexed(cpu, &extra); cpu->a = op_or(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xBA: ea = ea_extended(cpu); cpu->a = op_or(cpu, cpu->a, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* ADDA */
    case 0x8B: cpu->a = op_add8(cpu, cpu->a, fetch8(cpu), false); cycles = 2; break;
    case 0x9B: ea = ea_direct(cpu); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 4; break;
    case 0xAB: ea = ea_indexed(cpu, &extra); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 4 + extra; break;
    case 0xBB: ea = ea_extended(cpu); cpu->a = op_add8(cpu, cpu->a, bus_read8(cpu->bus, ea), false); cycles = 5; break;
    /* CMPX */
    case 0x8C: op_cmp16(cpu, cpu->x, fetch16(cpu)); cycles = 4; break;
    case 0x9C: ea = ea_direct(cpu); op_cmp16(cpu, cpu->x, bus_read16(cpu->bus, ea)); cycles = 6; break;
    case 0xAC: ea = ea_indexed(cpu, &extra); op_cmp16(cpu, cpu->x, bus_read16(cpu->bus, ea)); cycles = 6 + extra; break;
    case 0xBC: ea = ea_extended(cpu); op_cmp16(cpu, cpu->x, bus_read16(cpu->bus, ea)); cycles = 7; break;
    /* BSR */
    case 0x8D:
        { int8_t off = (int8_t)fetch8(cpu);
          push16(cpu, &cpu->s, cpu->pc);
          cpu->pc = (uint16_t)(cpu->pc + off); }
        cycles = 7; break;
    /* JSR direct */
    case 0x9D: ea = ea_direct(cpu); push16(cpu, &cpu->s, cpu->pc); cpu->pc = ea; cycles = 7; break;
    /* JSR indexed */
    case 0xAD: ea = ea_indexed(cpu, &extra); push16(cpu, &cpu->s, cpu->pc); cpu->pc = ea; cycles = 7 + extra; break;
    /* JSR extended */
    case 0xBD: ea = ea_extended(cpu); push16(cpu, &cpu->s, cpu->pc); cpu->pc = ea; cycles = 8; break;
    /* LDX */
    case 0x8E: cpu->x = op_ld16(cpu, fetch16(cpu)); cycles = 3; break;
    case 0x9E: ea = ea_direct(cpu); cpu->x = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 5; break;
    case 0xAE: ea = ea_indexed(cpu, &extra); cpu->x = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 5 + extra; break;
    case 0xBE: ea = ea_extended(cpu); cpu->x = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 6; break;
    /* STX */
    case 0x9F: ea = ea_direct(cpu); bus_write16(cpu->bus, ea, cpu->x); set_nz16(cpu, cpu->x); CC_CLR(cpu, CC_V); cycles = 5; break;
    case 0xAF: ea = ea_indexed(cpu, &extra); bus_write16(cpu->bus, ea, cpu->x); set_nz16(cpu, cpu->x); CC_CLR(cpu, CC_V); cycles = 5 + extra; break;
    case 0xBF: ea = ea_extended(cpu); bus_write16(cpu->bus, ea, cpu->x); set_nz16(cpu, cpu->x); CC_CLR(cpu, CC_V); cycles = 6; break;

    /* ===== 0xC0-0xFF: 8-bit ALU with B & 16-bit ops ===== */
    /* SUBB */
    case 0xC0: cpu->b = op_sub8(cpu, cpu->b, fetch8(cpu), false); cycles = 2; break;
    case 0xD0: ea = ea_direct(cpu); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 4; break;
    case 0xE0: ea = ea_indexed(cpu, &extra); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 4 + extra; break;
    case 0xF0: ea = ea_extended(cpu); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 5; break;
    /* CMPB */
    case 0xC1: op_cmp8(cpu, cpu->b, fetch8(cpu)); cycles = 2; break;
    case 0xD1: ea = ea_direct(cpu); op_cmp8(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xE1: ea = ea_indexed(cpu, &extra); op_cmp8(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xF1: ea = ea_extended(cpu); op_cmp8(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* SBCB */
    case 0xC2: cpu->b = op_sub8(cpu, cpu->b, fetch8(cpu), true); cycles = 2; break;
    case 0xD2: ea = ea_direct(cpu); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 4; break;
    case 0xE2: ea = ea_indexed(cpu, &extra); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 4 + extra; break;
    case 0xF2: ea = ea_extended(cpu); cpu->b = op_sub8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 5; break;
    /* ADDD */
    case 0xC3: CPU_SET_D(cpu, op_add16(cpu, CPU_D(cpu), fetch16(cpu))); cycles = 4; break;
    case 0xD3: ea = ea_direct(cpu); CPU_SET_D(cpu, op_add16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 6; break;
    case 0xE3: ea = ea_indexed(cpu, &extra); CPU_SET_D(cpu, op_add16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 6 + extra; break;
    case 0xF3: ea = ea_extended(cpu); CPU_SET_D(cpu, op_add16(cpu, CPU_D(cpu), bus_read16(cpu->bus, ea))); cycles = 7; break;
    /* ANDB */
    case 0xC4: cpu->b = op_and(cpu, cpu->b, fetch8(cpu)); cycles = 2; break;
    case 0xD4: ea = ea_direct(cpu); cpu->b = op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xE4: ea = ea_indexed(cpu, &extra); cpu->b = op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xF4: ea = ea_extended(cpu); cpu->b = op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* BITB */
    case 0xC5: op_and(cpu, cpu->b, fetch8(cpu)); cycles = 2; break;
    case 0xD5: ea = ea_direct(cpu); op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xE5: ea = ea_indexed(cpu, &extra); op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xF5: ea = ea_extended(cpu); op_and(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* LDB */
    case 0xC6: cpu->b = op_ld8(cpu, fetch8(cpu)); cycles = 2; break;
    case 0xD6: ea = ea_direct(cpu); cpu->b = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xE6: ea = ea_indexed(cpu, &extra); cpu->b = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xF6: ea = ea_extended(cpu); cpu->b = op_ld8(cpu, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* STB */
    case 0xD7: ea = ea_direct(cpu); bus_write8(cpu->bus, ea, cpu->b); set_nz8(cpu, cpu->b); CC_CLR(cpu, CC_V); cycles = 4; break;
    case 0xE7: ea = ea_indexed(cpu, &extra); bus_write8(cpu->bus, ea, cpu->b); set_nz8(cpu, cpu->b); CC_CLR(cpu, CC_V); cycles = 4 + extra; break;
    case 0xF7: ea = ea_extended(cpu); bus_write8(cpu->bus, ea, cpu->b); set_nz8(cpu, cpu->b); CC_CLR(cpu, CC_V); cycles = 5; break;
    /* EORB */
    case 0xC8: cpu->b = op_eor(cpu, cpu->b, fetch8(cpu)); cycles = 2; break;
    case 0xD8: ea = ea_direct(cpu); cpu->b = op_eor(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xE8: ea = ea_indexed(cpu, &extra); cpu->b = op_eor(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xF8: ea = ea_extended(cpu); cpu->b = op_eor(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* ADCB */
    case 0xC9: cpu->b = op_add8(cpu, cpu->b, fetch8(cpu), true); cycles = 2; break;
    case 0xD9: ea = ea_direct(cpu); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 4; break;
    case 0xE9: ea = ea_indexed(cpu, &extra); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 4 + extra; break;
    case 0xF9: ea = ea_extended(cpu); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), true); cycles = 5; break;
    /* ORB */
    case 0xCA: cpu->b = op_or(cpu, cpu->b, fetch8(cpu)); cycles = 2; break;
    case 0xDA: ea = ea_direct(cpu); cpu->b = op_or(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4; break;
    case 0xEA: ea = ea_indexed(cpu, &extra); cpu->b = op_or(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 4 + extra; break;
    case 0xFA: ea = ea_extended(cpu); cpu->b = op_or(cpu, cpu->b, bus_read8(cpu->bus, ea)); cycles = 5; break;
    /* ADDB */
    case 0xCB: cpu->b = op_add8(cpu, cpu->b, fetch8(cpu), false); cycles = 2; break;
    case 0xDB: ea = ea_direct(cpu); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 4; break;
    case 0xEB: ea = ea_indexed(cpu, &extra); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 4 + extra; break;
    case 0xFB: ea = ea_extended(cpu); cpu->b = op_add8(cpu, cpu->b, bus_read8(cpu->bus, ea), false); cycles = 5; break;
    /* LDD */
    case 0xCC: CPU_SET_D(cpu, op_ld16(cpu, fetch16(cpu))); cycles = 3; break;
    case 0xDC: ea = ea_direct(cpu); CPU_SET_D(cpu, op_ld16(cpu, bus_read16(cpu->bus, ea))); cycles = 5; break;
    case 0xEC: ea = ea_indexed(cpu, &extra); CPU_SET_D(cpu, op_ld16(cpu, bus_read16(cpu->bus, ea))); cycles = 5 + extra; break;
    case 0xFC: ea = ea_extended(cpu); CPU_SET_D(cpu, op_ld16(cpu, bus_read16(cpu->bus, ea))); cycles = 6; break;
    /* STD */
    case 0xDD: ea = ea_direct(cpu); bus_write16(cpu->bus, ea, CPU_D(cpu)); set_nz16(cpu, CPU_D(cpu)); CC_CLR(cpu, CC_V); cycles = 5; break;
    case 0xED: ea = ea_indexed(cpu, &extra); bus_write16(cpu->bus, ea, CPU_D(cpu)); set_nz16(cpu, CPU_D(cpu)); CC_CLR(cpu, CC_V); cycles = 5 + extra; break;
    case 0xFD: ea = ea_extended(cpu); bus_write16(cpu->bus, ea, CPU_D(cpu)); set_nz16(cpu, CPU_D(cpu)); CC_CLR(cpu, CC_V); cycles = 6; break;
    /* LDU */
    case 0xCE: cpu->u = op_ld16(cpu, fetch16(cpu)); cycles = 3; break;
    case 0xDE: ea = ea_direct(cpu); cpu->u = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 5; break;
    case 0xEE: ea = ea_indexed(cpu, &extra); cpu->u = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 5 + extra; break;
    case 0xFE: ea = ea_extended(cpu); cpu->u = op_ld16(cpu, bus_read16(cpu->bus, ea)); cycles = 6; break;
    /* STU */
    case 0xDF: ea = ea_direct(cpu); bus_write16(cpu->bus, ea, cpu->u); set_nz16(cpu, cpu->u); CC_CLR(cpu, CC_V); cycles = 5; break;
    case 0xEF: ea = ea_indexed(cpu, &extra); bus_write16(cpu->bus, ea, cpu->u); set_nz16(cpu, cpu->u); CC_CLR(cpu, CC_V); cycles = 5 + extra; break;
    case 0xFF: ea = ea_extended(cpu); bus_write16(cpu->bus, ea, cpu->u); set_nz16(cpu, cpu->u); CC_CLR(cpu, CC_V); cycles = 6; break;

    default:
        return 0;
    }

    return cycles;
}

/* ---- Hitachi 6309 ----
 *
 * Where the published descriptions disagree, this follows the behaviour that
 * the 6809Decoder project measured on real chips:
 * https://github.com/hoglet67/6809Decoder/wiki/Undocumented-6309-Behaviours */

/* Illegal instruction or division by zero. Handlers read MD to see which. */
static int trap_6309(cpu_t *cpu, uint8_t md_flag) {
    cpu->md |= md_flag;
    CC_SET(cpu, CC_E);
    push_state(cpu);
    cpu->pc = bus_read16(cpu->bus, 0xFFF0);
    return is_native(cpu) ? 22 : 20;
}

static bool is_8bit_reg(int id) {
    return id >= REG_A;
}

/* A register as TFR and EXG see it: 8-bit ones appear in both halves */
static uint16_t get_reg_6309(cpu_t *cpu, int id) {
    switch (id) {
    case REG_W:     return CPU_W(cpu);
    case REG_V:     return cpu->v;
    case REG_E:     return (uint16_t)(cpu->e * 0x101);
    case REG_F:     return (uint16_t)(cpu->f * 0x101);
    case REG_ZERO:
    case REG_ZERO2: return 0;
    default: {
        uint16_t val = get_reg(cpu, id);
        return is_8bit_reg(id) ? (uint16_t)(val * 0x101) : val;
    }
    }
}

/* A, E and DP take the high half of the value; B, F and CC the low half */
static void set_reg_6309(cpu_t *cpu, int id, uint16_t val) {
    switch (id) {
    case REG_W:     CPU_SET_W(cpu, val); break;
    case REG_V:     cpu->v = val; break;
    case REG_E:     cpu->e = (uint8_t)(val >> 8); break;
    case REG_F:     cpu->f = (uint8_t)val; break;
    case REG_ZERO:
    case REG_ZERO2: break;
    case REG_A:
    case REG_DP:    set_reg(cpu, id, val >> 8); break;
    default:        set_reg(cpu, id, val); break;
    }
}

/* ADDR, ADCR, SUBR, SBCR, ANDR, ORR, EORR, CMPR */
static void op_register(cpu_t *cpu, int op) {
    uint8_t post = fetch8(cpu);
    int src = post >> 4;
    int dst = post & 0x0F;
    bool wide = !is_8bit_reg(dst);
    bool carry = (op & 1) && CC_TST(cpu, CC_C);
    uint8_t half = cpu->cc & CC_H; /* not affected */
    uint16_t a = get_reg_6309(cpu, dst);
    uint16_t b = get_reg_6309(cpu, src);
    uint16_t result;

    /* An 8-bit source for a 16-bit operation stands for the pair it is in */
    if (wide) {
        switch (src) {
        case REG_A: case REG_B: b = CPU_D(cpu); break;
        case REG_E: case REG_F: b = CPU_W(cpu); break;
        case REG_CC: b = cpu->cc; break;
        case REG_DP: b = (uint16_t)(cpu->dp << 8); break;
        default: break;
        }
    }

    switch (op) {
    case 0: case 1:
        result = wide ? op_adc16(cpu, a, b, carry)
                      : op_add8(cpu, (uint8_t)a, (uint8_t)b, op == 1);
        break;
    case 4: case 5: case 6:
        result = op == 4 ? (a & b) : op == 5 ? (a | b) : (a ^ b);
        result = wide ? op_ld16(cpu, result) : op_ld8(cpu, (uint8_t)result);
        break;
    default: /* SUBR, SBCR, CMPR */
        if (op == 7)
            carry = false;
        result = wide ? op_sbc16(cpu, a, b, carry)
                      : op_sub8(cpu, (uint8_t)a, (uint8_t)b, op == 3);
        break;
    }
    cpu->cc = (uint8_t)((cpu->cc & ~CC_H) | half);

    if (op == 7)
        return;
    if (dst == REG_CC) {
        /* The result goes in first, then the flags are set on top of it */
        uint8_t changed = CC_N | CC_Z | CC_V | (op < 4 ? CC_C : 0);
        cpu->cc = (uint8_t)(result | (cpu->cc & changed));
    } else {
        set_reg_6309(cpu, dst, wide ? result : (uint16_t)(result * 0x101));
    }
}

/* Operations on D or W: false if there is no such one */
static bool op_unary16(cpu_t *cpu, int op, uint16_t *reg) {
    uint16_t val = *reg;
    uint16_t r = val;
    bool carry = CC_TST(cpu, CC_C) != 0;

    switch (op) {
    case 0x0: r = op_sub16(cpu, 0, val); break;                       /* NEG */
    case 0x3: r = op_ld16(cpu, (uint16_t)~val); CC_SET(cpu, CC_C); break; /* COM */
    case 0x4: r = val >> 1; break;                                    /* LSR */
    case 0x6: r = (uint16_t)((val >> 1) | (carry << 15)); break;      /* ROR */
    case 0x7: r = (uint16_t)((val >> 1) | (val & 0x8000)); break;     /* ASR */
    case 0x8: r = (uint16_t)(val << 1); break;                        /* ASL */
    case 0x9: r = (uint16_t)((val << 1) | carry); break;              /* ROL */
    case 0xA: r = (uint16_t)(val - 1); CC_PUT(cpu, CC_V, val == 0x8000); break; /* DEC */
    case 0xC: r = (uint16_t)(val + 1); CC_PUT(cpu, CC_V, val == 0x7FFF); break; /* INC */
    case 0xD: CC_CLR(cpu, CC_V); break;                               /* TST */
    case 0xF: r = op_clr(cpu); break;                                 /* CLR */
    default:  return false;
    }
    if (op == 0x4 || op == 0x6 || op == 0x7)
        CC_PUT(cpu, CC_C, val & 1);
    if (op == 0x8 || op == 0x9) {
        CC_PUT(cpu, CC_C, val & 0x8000);
        CC_PUT(cpu, CC_V, (val ^ r) & 0x8000);
    }
    set_nz16(cpu, r);
    *reg = r;
    return true;
}

static uint32_t get_q(const cpu_t *cpu) {
    return ((uint32_t)CPU_D(cpu) << 16) | CPU_W(cpu);
}

static void set_q(cpu_t *cpu, uint32_t val) {
    CPU_SET_D(cpu, (uint16_t)(val >> 16));
    CPU_SET_W(cpu, (uint16_t)val);
}

/* On real chips Z only looks at the top half of a 32-bit value, and V is left
 * alone */
static void set_nz_q(cpu_t *cpu, uint32_t val) {
    set_nz16(cpu, (uint16_t)(val >> 16));
}

static int op_muld(cpu_t *cpu, uint16_t operand) {
    int32_t result = (int32_t)(int16_t)CPU_D(cpu) * (int16_t)operand;
    /* Each change of sign takes a cycle */
    int cycles = (CPU_D(cpu) >> 15) + (operand >> 15);
    if (cycles == 1)
        cycles = 2;
    set_q(cpu, (uint32_t)result);
    set_nz_q(cpu, (uint32_t)result);
    return cycles;
}

/* DIVD and DIVQ divide the sizes of the numbers, then correct the signs. They
 * return the quotient and change the dividend to the remainder. If the quotient
 * has too many bits, *dividend becomes positive and false is returned. */
static bool divide(cpu_t *cpu, uint32_t *dividend, uint32_t divisor, int bits,
                   uint32_t *quotient, int *cycles) {
    uint32_t sign = 1u << (2 * bits - 1);
    uint32_t mask = sign | (sign - 1);
    uint32_t half = 1u << (bits - 1);
    bool negative = (*dividend & sign) != 0;
    bool opposite = negative;

    *cycles = 0;
    if (negative) {
        *dividend = (0u - *dividend) & mask;
        ++*cycles;
    }
    if (divisor & half) {
        divisor = half * 2 - divisor;
        opposite = !opposite;
        ++*cycles;
    }

    *quotient = *dividend / divisor;
    if (*quotient >= half * 2) {
        CC_PUT(cpu, CC_N, negative);
        CC_CLR(cpu, CC_Z);
        CC_SET(cpu, CC_V);
        CC_CLR(cpu, CC_C);
        return false;
    }

    *dividend %= divisor;
    if (negative)
        *dividend = 0u - *dividend;
    CC_PUT(cpu, CC_C, *quotient & 1);
    CC_PUT(cpu, CC_V, *quotient & half);
    if (opposite && !(*quotient & half))
        *quotient = 0u - *quotient;
    CC_PUT(cpu, CC_N, *quotient & half);
    CC_PUT(cpu, CC_Z, *quotient == 0);
    return true;
}

static int trap_division(cpu_t *cpu) {
    CC_CLR(cpu, CC_N);
    CC_SET(cpu, CC_Z);
    CC_CLR(cpu, CC_V);
    trap_6309(cpu, MD_DZ);
    return is_native(cpu) ? 0 : -2;
}

/* These return the difference from the usual number of cycles */
static int op_divd(cpu_t *cpu, uint8_t divisor) {
    uint32_t value = CPU_D(cpu);
    uint32_t quotient;
    int cycles;

    if (divisor == 0)
        return trap_division(cpu);
    if (!divide(cpu, &value, divisor, 8, &quotient, &cycles)) {
        CPU_SET_D(cpu, (uint16_t)value);
        return cycles - 13;
    }
    cpu->a = (uint8_t)value;
    cpu->b = (uint8_t)quotient;
    return CC_TST(cpu, CC_V) ? cycles - 1 : cycles;
}

static int op_divq(cpu_t *cpu, uint16_t divisor) {
    uint32_t value = get_q(cpu);
    uint32_t quotient;
    int cycles;

    if (divisor == 0)
        return trap_division(cpu) - 8;
    if (!divide(cpu, &value, divisor, 16, &quotient, &cycles)) {
        set_q(cpu, value);
        return cycles - 21;
    }
    CPU_SET_D(cpu, (uint16_t)value);
    CPU_SET_W(cpu, (uint16_t)quotient);
    return cycles;
}

/* BAND, BIAND, BOR, BIOR, BEOR, BIEOR, LDBT, STBT: one bit of A, B or CC, and
 * one bit of a direct page byte */
static void op_bit_transfer(cpu_t *cpu, int op) {
    uint8_t post = fetch8(cpu);
    uint16_t ea = ea_direct(cpu);
    uint8_t mem = bus_read8(cpu->bus, ea);
    uint8_t none = 0;
    uint8_t *regs[4] = { &cpu->cc, &cpu->a, &cpu->b, &none };
    uint8_t *reg = regs[post >> 6];
    int mem_bit = (post >> 3) & 7;
    int reg_bit = post & 7;
    int m = (mem >> mem_bit) & 1;
    int r = (*reg >> reg_bit) & 1;

    if (op == 7) {
        bus_write8(cpu->bus, ea, (uint8_t)((mem & ~(1 << mem_bit)) | (r << mem_bit)));
        return;
    }
    if (op == 1 || op == 3 || op == 5)
        m = !m;
    switch (op) {
    case 0: case 1: r &= m; break;
    case 2: case 3: r |= m; break;
    case 4: case 5: r ^= m; break;
    default:        r = m; break;
    }
    *reg = (uint8_t)((*reg & ~(1 << reg_bit)) | (r << reg_bit));
}

/* TFM: move one byte, and stay on the instruction until W is 0 */
static int op_tfm(cpu_t *cpu, int op) {
    static const int8_t src_step[4] = { 1, -1, 1, 0 };
    static const int8_t dst_step[4] = { 1, -1, 0, 1 };
    uint8_t post = fetch8(cpu);
    int src = post >> 4;
    int dst = post & 0x0F;
    uint16_t count = CPU_W(cpu);

    CC_PUT(cpu, CC_Z, count == 0);
    if (src > REG_S || dst > REG_S)
        return trap_6309(cpu, MD_IL) + 3;
    if (count == 0)
        return 6;

    uint16_t addr = get_reg(cpu, src);
    uint8_t val = bus_read8(cpu->bus, addr);
    set_reg(cpu, src, (uint16_t)(addr + src_step[op]));
    addr = get_reg(cpu, dst); /* may be the same register */
    bus_write8(cpu->bus, addr, val);
    set_reg(cpu, dst, (uint16_t)(addr + dst_step[op]));
    CPU_SET_W(cpu, (uint16_t)(count - 1));
    cpu->pc -= 3;
    cpu->repeating = true;
    return 3;
}

/* Cycles by addressing mode, given those for the direct mode */
static int mode_cycles(addr_mode_t mode, int direct, int extra) {
    return mode == MODE_IMM ? direct - 2 : mode == MODE_EXT ? direct + 1 : direct + extra;
}

static int execute_6309_page1(cpu_t *cpu, uint8_t opcode) {
    int row = opcode >> 4;
    int col = opcode & 0x0F;
    int extra;

    /* OIM, AIM, EIM, TIM: an immediate value and a memory byte */
    if ((row == 0 || row == 6 || row == 7) &&
        (col == 0x1 || col == 0x2 || col == 0x5 || col == 0xB)) {
        uint8_t imm = fetch8(cpu);
        uint16_t ea = effective_addr(cpu, row == 0 ? MODE_DIR : row == 6 ? MODE_IDX : MODE_EXT,
                                     &extra);
        uint8_t val = bus_read8(cpu->bus, ea);
        val = col == 0x1 ? op_or(cpu, val, imm)
            : col == 0x5 ? op_eor(cpu, val, imm) : op_and(cpu, val, imm);
        if (col != 0xB)
            bus_write8(cpu->bus, ea, val);
        return (col == 0xB ? 4 : 6) + (row != 0) + extra;
    }

    switch (opcode) {
    case 0x14: /* SEXW */
        CPU_SET_D(cpu, (cpu->e & 0x80) ? 0xFFFF : 0);
        CC_PUT(cpu, CC_N, cpu->e & 0x80);
        CC_PUT(cpu, CC_Z, CPU_W(cpu) == 0);
        return 4;
    case 0x1E: { /* EXG */
        uint8_t post = fetch8(cpu);
        uint16_t first = get_reg_6309(cpu, post >> 4);
        uint16_t second = get_reg_6309(cpu, post & 0x0F);
        set_reg_6309(cpu, post >> 4, second);
        set_reg_6309(cpu, post & 0x0F, first);
        return 8;
    }
    case 0x1F: { /* TFR */
        uint8_t post = fetch8(cpu);
        set_reg_6309(cpu, post & 0x0F, get_reg_6309(cpu, post >> 4));
        return 6;
    }
    case 0xCD: { /* LDQ immediate */
        uint32_t high = fetch16(cpu);
        set_q(cpu, (high << 16) | fetch16(cpu));
        set_nz_q(cpu, get_q(cpu));
        return 5;
    }
    default:
        return 0;
    }
}

static int execute_6309_page2(cpu_t *cpu, uint8_t opcode) {
    int row = opcode >> 4;
    int col = opcode & 0x0F;
    addr_mode_t mode = (addr_mode_t)(row & 3);
    int extra;
    uint16_t d = CPU_D(cpu);
    uint16_t w = CPU_W(cpu);

    if (row == 3 && col < 8) {
        op_register(cpu, col);
        return 4;
    }
    switch (opcode) {
    case 0x38: push16(cpu, &cpu->s, w); return 6;                    /* PSHSW */
    case 0x39: CPU_SET_W(cpu, pull16(cpu, &cpu->s)); return 6;       /* PULSW */
    case 0x3A: push16(cpu, &cpu->u, w); return 6;                    /* PSHUW */
    case 0x3B: CPU_SET_W(cpu, pull16(cpu, &cpu->u)); return 6;       /* PULUW */
    default: break;
    }

    if (row == 4) {
        if (!op_unary16(cpu, col, &d))
            return 0;
        CPU_SET_D(cpu, d);
        return 3;
    }
    if (row == 5) {
        if (col == 0x0 || col == 0x7 || col == 0x8 || !op_unary16(cpu, col, &w))
            return 0;
        CPU_SET_W(cpu, w);
        return 3;
    }

    if (row >= 0xD && (col == 0xC || col == 0xD)) { /* LDQ, STQ */
        uint16_t ea = effective_addr(cpu, mode, &extra);
        if (col == 0xC) {
            uint32_t high = bus_read16(cpu->bus, ea);
            set_q(cpu, (high << 16) | bus_read16(cpu->bus, (uint16_t)(ea + 2)));
        } else {
            bus_write16(cpu->bus, ea, CPU_D(cpu));
            bus_write16(cpu->bus, (uint16_t)(ea + 2), CPU_W(cpu));
        }
        set_nz_q(cpu, get_q(cpu));
        return mode_cycles(mode, 8, extra);
    }

    if (row < 0x8 || row > 0xB || col > 0xB || col == 0x3 || opcode == 0x87)
        return 0;
    if (col == 0x7) { /* STW */
        uint16_t ea = effective_addr(cpu, mode, &extra);
        w = CPU_W(cpu); /* the address may have changed it */
        bus_write16(cpu->bus, ea, w);
        op_ld16(cpu, w);
        return mode_cycles(mode, 6, extra);
    }

    bool carry = CC_TST(cpu, CC_C) != 0;
    uint16_t operand = read_operand16(cpu, mode, &extra);
    w = CPU_W(cpu);
    switch (col) {
    case 0x0: CPU_SET_W(cpu, op_sub16(cpu, w, operand)); break;
    case 0x1: op_cmp16(cpu, w, operand); break;
    case 0x2: CPU_SET_D(cpu, op_sbc16(cpu, d, operand, carry)); break;
    case 0x4: CPU_SET_D(cpu, op_ld16(cpu, d & operand)); break;
    case 0x5: op_ld16(cpu, d & operand); break;
    case 0x6: CPU_SET_W(cpu, op_ld16(cpu, operand)); return mode_cycles(mode, 6, extra);
    case 0x8: CPU_SET_D(cpu, op_ld16(cpu, d ^ operand)); break;
    case 0x9: CPU_SET_D(cpu, op_adc16(cpu, d, operand, carry)); break;
    case 0xA: CPU_SET_D(cpu, op_ld16(cpu, d | operand)); break;
    case 0xB: CPU_SET_W(cpu, op_add16(cpu, w, operand)); break;
    }
    return mode_cycles(mode, 7, extra);
}

static int execute_6309_page3(cpu_t *cpu, uint8_t opcode) {
    int row = opcode >> 4;
    int col = opcode & 0x0F;
    addr_mode_t mode = (addr_mode_t)(row & 3);
    int extra;

    if (row == 3 && col < 8) {
        op_bit_transfer(cpu, col);
        return col == 7 ? 8 : 7;
    }
    if (row == 3 && col < 0xC)
        return op_tfm(cpu, col - 8);
    if (opcode == 0x3C) { /* BITMD: tests the trap flags, and clears those */
        uint8_t tested = fetch8(cpu) & (MD_IL | MD_DZ);
        CC_PUT(cpu, CC_Z, !(cpu->md & tested));
        cpu->md &= (uint8_t)~tested;
        return 4;
    }
    if (opcode == 0x3D) { /* LDMD */
        uint8_t modes = fetch8(cpu) & (MD_NM | MD_FM);
        cpu->md = (uint8_t)((cpu->md & ~(MD_NM | MD_FM)) | modes);
        return 5;
    }

    uint8_t *reg = (row == 4 || (row >= 0x8 && row <= 0xB)) ? &cpu->e : &cpu->f;
    if (row == 4 || row == 5) {
        switch (col) {
        case 0x3: *reg = op_com(cpu, *reg); return 3;
        case 0xA: *reg = op_dec(cpu, *reg); return 3;
        case 0xC: *reg = op_inc(cpu, *reg); return 3;
        case 0xD: op_tst(cpu, *reg); return 3;
        case 0xF: *reg = op_clr(cpu); return 3;
        default:  return 0;
        }
    }
    if (row < 8)
        return 0;

    if (row <= 0xB && col >= 0xE) { /* DIVQ, MULD */
        uint16_t operand = read_operand16(cpu, mode, &extra);
        if (col == 0xE)
            return mode_cycles(mode, 36, extra) + op_divq(cpu, operand);
        return mode_cycles(mode, 30, extra) + op_muld(cpu, operand);
    }
    bool is_store = col == 0x7 && mode != MODE_IMM;
    bool is_divd = col == 0xD && row <= 0xB;
    if (!is_store && !is_divd && col != 0x0 && col != 0x1 && col != 0x6 && col != 0xB)
        return 0;

    uint16_t ea = mode == MODE_IMM ? cpu->pc++ : effective_addr(cpu, mode, &extra);
    if (mode == MODE_IMM)
        extra = 0;
    if (is_store) {
        bus_write8(cpu->bus, ea, *reg);
        op_ld8(cpu, *reg);
        return mode_cycles(mode, 5, extra);
    }
    uint8_t operand = bus_read8(cpu->bus, ea);
    if (is_divd)
        return mode_cycles(mode, 27, extra) + op_divd(cpu, operand);
    switch (col) {
    case 0x0: *reg = op_sub8(cpu, *reg, operand, false); break;
    case 0x1: op_cmp8(cpu, *reg, operand); break;
    case 0x6: *reg = op_ld8(cpu, operand); break;
    default:  *reg = op_add8(cpu, *reg, operand, false); break;
    }
    return mode_cycles(mode, 5, extra);
}

/* How many cycles fewer an instruction takes in native mode. Indexed addressing
 * and instructions that save all the registers are not counted here. */
static int native_saving(uint8_t prefix, uint8_t opcode) {
    int row = opcode >> 4;
    int col = opcode & 0x0F;

    switch (row) {
    case 0x0: case 0x6: case 0x7:
        if (col == 0x1 || col == 0x2 || col == 0x5 || col == 0xB)
            return 0;
        return (row != 6) + (col == 0xD);
    case 0x1: {
        static const uint8_t saving[16] = { 0, 0, 1, 1, 0, 0, 1, 2, 0, 1, 0, 0, 0, 1, 3, 2 };
        return saving[col];
    }
    case 0x2:
        return 0;
    case 0x3:
        if (prefix == 0x11)
            return col < 8;
        if (prefix == 0x10)
            return 0;
        return col == 0xA ? 2 : (col >= 4 && col <= 7) || col == 0x9 || col == 0xD;
    case 0x4: case 0x5:
        return 1;
    default: {
        bool memory16 = col == 0x3 || (col == 0xC && row <= 0xB); /* 16-bit arithmetic */
        if (prefix == 0x10 && row <= 0xB)
            memory16 = col <= 0xC && col != 0x6 && col != 0x7;
        bool jump = !prefix && (opcode == 0x8D || opcode == 0xAD);
        return (row & 1) + (memory16 || jump);
    }
    }
}

/* True if the next instruction uses an indexed mode that doesn't exist */
static bool has_illegal_index(cpu_t *cpu, uint8_t prefix, uint8_t opcode) {
    int row = opcode >> 4;
    bool indexed = row == 0xA || row == 0xE ||
                   (!prefix && (row == 6 || (opcode >= 0x30 && opcode <= 0x33)));
    if (!indexed)
        return false;

    int col = opcode & 0x0F;
    bool after_imm = row == 6 && (col == 0x1 || col == 0x2 || col == 0x5 || col == 0xB);
    uint8_t pb = bus_read8(cpu->bus, (uint16_t)(cpu->pc + after_imm));
    return (pb & 0x9F) == 0x92 || ((pb & 0x9F) == 0x9F && pb != 0x9F);
}

static int execute_6309(cpu_t *cpu, uint8_t prefix, uint8_t opcode) {
    /* The instruction may be the one that changes the mode */
    bool native = is_native(cpu);

    if (has_illegal_index(cpu, prefix, opcode)) {
        cpu->pc++;
        return trap_6309(cpu, MD_IL);
    }

    int cycles = prefix == 0x10 ? execute_6309_page2(cpu, opcode)
               : prefix == 0x11 ? execute_6309_page3(cpu, opcode)
                                : execute_6309_page1(cpu, opcode);
    if (cycles == 0 && !(prefix == 0x10 && opcode == 0x20))
        cycles = execute_6809(cpu, prefix, opcode);
    if (cycles == 0)
        return trap_6309(cpu, MD_IL);
    return native ? cycles - native_saving(prefix, opcode) : cycles;
}

/* Execute one instruction and return its cycle count */
static int execute(cpu_t *cpu) {
    uint8_t prefix = 0;
    uint8_t opcode = fetch8(cpu);
    if (opcode == 0x10 || opcode == 0x11) {
        prefix = opcode;
        opcode = fetch8(cpu);
    }

    if (cpu->is_6309)
        return execute_6309(cpu, prefix, opcode);
    int cycles = execute_6809(cpu, prefix, opcode);
    return cycles ? cycles : 2; /* no such instruction: skip it */
}

int cpu_step(cpu_t *cpu) {
    int cycles;

    cpu->repeating = false;

    if (cpu->wait_irq && wait_is_over(cpu))
        cpu->wait_irq = false;

    if (cpu->halted || cpu->wait_irq) {
        cycles = 1; /* time passes, nothing executes */
    } else {
        cycles = handle_interrupts(cpu);
        if (cycles == 0)
            cycles = execute(cpu);
    }

    cpu->cycles += (uint64_t)cycles;
    return cycles;
}

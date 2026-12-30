#include <stdio.h>
#include <string.h>
#include "disasm.h"

/* Opcode mnemonics for page 0 */
typedef struct {
    const char *mnemonic;
    int operand_size;  /* 0=inherent, 1=imm8/rel8, 2=imm16/rel16, -1=indexed postbyte, -2=direct, -3=extended */
} opinfo_t;

/* Addressing mode suffixes for ALU group:
   bits 4-5 of opcode: 00=imm, 01=direct, 10=indexed, 11=extended */

static const char *mnemonics_00[16] = {
    "NEG",  "???",  "???",  "COM",  "LSR",  "???",  "ROR",  "ASR",
    "ASL",  "ROL",  "DEC",  "???",  "INC",  "TST",  "JMP",  "CLR"
};

static const char *alu_a_mn[16] = {
    "SUBA", "CMPA", "SBCA", "SUBD", "ANDA", "BITA", "LDA",  "STA",
    "EORA", "ADCA", "ORA",  "ADDA", "CMPX", "BSR",  "LDX",  "STX"
};

static const char *alu_b_mn[16] = {
    "SUBB", "CMPB", "SBCB", "ADDD", "ANDB", "BITB", "LDB",  "STB",
    "EORB", "ADCB", "ORB",  "ADDB", "LDD",  "STD",  "LDU",  "STU"
};

static const char *branch_mn[16] = {
    "BRA",  "BRN",  "BHI",  "BLS",  "BCC",  "BCS",  "BNE",  "BEQ",
    "BVC",  "BVS",  "BPL",  "BMI",  "BGE",  "BLT",  "BGT",  "BLE"
};

static const char *lbranch_mn[16] = {
    "LBRA", "LBRN", "LBHI", "LBLS", "LBCC", "LBCS", "LBNE", "LBEQ",
    "LBVC", "LBVS", "LBPL", "LBMI", "LBGE", "LBLT", "LBGT", "LBLE"
};

static const char *idx_reg_name[4] = { "X", "Y", "U", "S" };

static const char *reg_name_6309[16] = {
    "D", "X", "Y", "U", "S", "PC", "W", "V",
    "A", "B", "CC", "DP", "0", "0", "E", "F"
};

static int disasm_indexed(bus_t *bus, bool is_6309, uint16_t addr, char *buf, int buf_size,
                          int pos) {
    uint8_t pb = bus_read8(bus, addr);
    int bytes = 1;
    const char *reg = idx_reg_name[(pb >> 5) & 3];
    char tmp[64];

    if (!(pb & 0x80)) {
        /* 5-bit offset */
        int8_t off = (int8_t)(pb & 0x1F);
        if (off & 0x10) off = (int8_t)(off | 0xFFE0);
        snprintf(tmp, sizeof(tmp), "%d,%s", off, reg);
    } else if (is_6309 && ((pb & 0x9F) == 0x8F || (pb & 0x9F) == 0x90)) {
        /* Based on W instead of an index register */
        bool indirect = (pb & 0x10) != 0;
        const char *pre = indirect ? "[" : "";
        const char *post = indirect ? "]" : "";
        switch ((pb >> 5) & 3) {
        case 0: snprintf(tmp, sizeof(tmp), "%s,W%s", pre, post); break;
        case 1:
            snprintf(tmp, sizeof(tmp), "%s%d,W%s", pre,
                     (int16_t)bus_read16(bus, (uint16_t)(addr + 1)), post);
            bytes += 2;
            break;
        case 2: snprintf(tmp, sizeof(tmp), "%s,W++%s", pre, post); break;
        case 3: snprintf(tmp, sizeof(tmp), "%s,--W%s", pre, post); break;
        }
    } else if (is_6309 && ((pb & 0x9F) == 0x92 || ((pb & 0x9F) == 0x9F && pb != 0x9F))) {
        snprintf(tmp, sizeof(tmp), "???"); /* the CPU traps it */
    } else {
        bool indirect = (pb & 0x10) != 0;
        const char *pre = indirect ? "[" : "";
        const char *post = indirect ? "]" : "";

        switch (pb & 0x0F) {
        case 0x00: snprintf(tmp, sizeof(tmp), "%s,%s+%s", pre, reg, post); break;
        case 0x01: snprintf(tmp, sizeof(tmp), "%s,%s++%s", pre, reg, post); break;
        case 0x02: snprintf(tmp, sizeof(tmp), "%s,-%s%s", pre, reg, post); break;
        case 0x03: snprintf(tmp, sizeof(tmp), "%s,--%s%s", pre, reg, post); break;
        case 0x04: snprintf(tmp, sizeof(tmp), "%s,%s%s", pre, reg, post); break;
        case 0x05: snprintf(tmp, sizeof(tmp), "%sB,%s%s", pre, reg, post); break;
        case 0x06: snprintf(tmp, sizeof(tmp), "%sA,%s%s", pre, reg, post); break;
        case 0x08: {
            int8_t off = (int8_t)bus_read8(bus, (uint16_t)(addr + 1));
            bytes++;
            snprintf(tmp, sizeof(tmp), "%s%d,%s%s", pre, off, reg, post);
            break;
        }
        case 0x09: {
            int16_t off = (int16_t)bus_read16(bus, (uint16_t)(addr + 1));
            bytes += 2;
            snprintf(tmp, sizeof(tmp), "%s%d,%s%s", pre, off, reg, post);
            break;
        }
        case 0x0B: snprintf(tmp, sizeof(tmp), "%sD,%s%s", pre, reg, post); break;
        case 0x0C: {
            int8_t off = (int8_t)bus_read8(bus, (uint16_t)(addr + 1));
            bytes++;
            uint16_t target = (uint16_t)(addr + bytes + off);
            snprintf(tmp, sizeof(tmp), "%s$%04X,PCR%s", pre, target, post);
            break;
        }
        case 0x0D: {
            int16_t off = (int16_t)bus_read16(bus, (uint16_t)(addr + 1));
            bytes += 2;
            uint16_t target = (uint16_t)(addr + bytes + off);
            snprintf(tmp, sizeof(tmp), "%s$%04X,PCR%s", pre, target, post);
            break;
        }
        case 0x0F:
            if (indirect) {
                uint16_t ea = bus_read16(bus, (uint16_t)(addr + 1));
                bytes += 2;
                snprintf(tmp, sizeof(tmp), "[$%04X]", ea);
            } else {
                snprintf(tmp, sizeof(tmp), "???");
            }
            break;
        default: /* 7, $A and $E */
            if (is_6309) {
                int mode = pb & 0x0F;
                snprintf(tmp, sizeof(tmp), "%s%s,%s%s", pre,
                         mode == 0x07 ? "E" : mode == 0x0A ? "F" : "W", reg, post);
            } else {
                snprintf(tmp, sizeof(tmp), "???");
            }
            break;
        }
    }

    pos += snprintf(buf + pos, buf_size - pos, "%s", tmp);
    (void)pos;
    return bytes;
}

static const char *tfr_reg_name(int r) {
    static const char *names[] = {
        "D", "X", "Y", "U", "S", "PC", "?", "?",
        "A", "B", "CC", "DP", "?", "?", "?", "?"
    };
    return names[r & 0x0F];
}

static void format_push_regs(uint8_t post, bool is_s, char *buf, int buf_size) {
    int pos = 0;
    const char *sep = "";
    if (post & 0x01) { pos += snprintf(buf + pos, buf_size - pos, "%sCC", sep); sep = ","; }
    if (post & 0x02) { pos += snprintf(buf + pos, buf_size - pos, "%sA", sep); sep = ","; }
    if (post & 0x04) { pos += snprintf(buf + pos, buf_size - pos, "%sB", sep); sep = ","; }
    if (post & 0x08) { pos += snprintf(buf + pos, buf_size - pos, "%sDP", sep); sep = ","; }
    if (post & 0x10) { pos += snprintf(buf + pos, buf_size - pos, "%sX", sep); sep = ","; }
    if (post & 0x20) { pos += snprintf(buf + pos, buf_size - pos, "%sY", sep); sep = ","; }
    if (post & 0x40) { pos += snprintf(buf + pos, buf_size - pos, "%s%s", sep, is_s ? "U" : "S"); sep = ","; }
    if (post & 0x80) { pos += snprintf(buf + pos, buf_size - pos, "%sPC", sep); }
    (void)pos;
}

/* ---- 6309 only instructions ---- */

/* Print the operand of an instruction whose operand starts at addr, and return
 * the number of operand bytes. mode is 0 to 3: immediate, direct, indexed,
 * extended. */
static int disasm_operand(bus_t *bus, uint16_t addr, int mode, int imm_size,
                          char *buf, int buf_size, int pos) {
    switch (mode) {
    case 0:
        if (imm_size == 4)
            snprintf(buf + pos, buf_size - pos, "#$%04X%04X", bus_read16(bus, addr),
                     bus_read16(bus, (uint16_t)(addr + 2)));
        else if (imm_size == 2)
            snprintf(buf + pos, buf_size - pos, "#$%04X", bus_read16(bus, addr));
        else
            snprintf(buf + pos, buf_size - pos, "#$%02X", bus_read8(bus, addr));
        return imm_size;
    case 1:
        snprintf(buf + pos, buf_size - pos, "$%02X", bus_read8(bus, addr));
        return 1;
    case 2:
        return disasm_indexed(bus, true, addr, buf, buf_size, pos);
    default:
        snprintf(buf + pos, buf_size - pos, "$%04X", bus_read16(bus, addr));
        return 2;
    }
}

/* Returns the length, or 0 for an instruction that is the same on the 6809 */
static int disasm_6309(bus_t *bus, uint16_t addr, char *buf, int buf_size) {
    static const char *imm_mn[16] = {
        [0x1] = "OIM", [0x2] = "AIM", [0x5] = "EIM", [0xB] = "TIM"
    };
    static const char *reg_mn[8] = {
        "ADDR", "ADCR", "SUBR", "SBCR", "ANDR", "ORR", "EORR", "CMPR"
    };
    static const char *push_mn[4] = { "PSHSW", "PULSW", "PSHUW", "PULUW" };
    static const char *bit_mn[8] = {
        "BAND", "BIAND", "BOR", "BIOR", "BEOR", "BIEOR", "LDBT", "STBT"
    };
    static const char *bit_reg[4] = { "CC", "A", "B", "?" };
    static const char *tfm_format[4] = {
        "TFM   %s+,%s+", "TFM   %s-,%s-", "TFM   %s+,%s", "TFM   %s,%s+"
    };
    static const char *page2_mn[16] = {
        "SUBW", "CMPW", "SBCD", NULL, "ANDD", "BITD", "LDW", "STW",
        "EORD", "ADCD", "ORD", "ADDW"
    };
    static const char *page3_mn[16] = {
        [0x0] = "SUB", [0x1] = "CMP", [0x6] = "LD", [0x7] = "ST", [0xB] = "ADD"
    };

    uint8_t opcode = bus_read8(bus, addr);
    uint16_t next = (uint16_t)(addr + 1);
    int page = 1;
    if (opcode == 0x10 || opcode == 0x11) {
        page = opcode == 0x10 ? 2 : 3;
        opcode = bus_read8(bus, next++);
    }
    int length = (uint16_t)(next - addr);
    uint8_t post = bus_read8(bus, next);
    int row = opcode >> 4;
    int col = opcode & 0x0F;
    int mode = row & 3;
    char name[8];
    const char *mn = NULL;
    int imm_size = 2;

    if (page == 1) {
        if ((row == 0 || row == 6 || row == 7) && imm_mn[col]) {
            int pos = snprintf(buf, buf_size, "%-6s#$%02X,", imm_mn[col], post);
            mode = row == 0 ? 1 : row == 6 ? 2 : 3;
            return length + 1 + disasm_operand(bus, (uint16_t)(next + 1), mode, 0,
                                               buf, buf_size, pos);
        }
        if (opcode == 0x14) {
            snprintf(buf, buf_size, "SEXW");
            return length;
        }
        if (opcode == 0x1E || opcode == 0x1F) {
            snprintf(buf, buf_size, "%-6s%s,%s", opcode == 0x1E ? "EXG" : "TFR",
                     reg_name_6309[post >> 4], reg_name_6309[post & 0x0F]);
            return length + 1;
        }
        if (opcode == 0xCD) {
            mn = "LDQ";
            imm_size = 4;
        }
    } else if (page == 2) {
        if (opcode == 0x20) { /* no long BRA here on the 6309 */
            snprintf(buf, buf_size, "???  ($10 $20)");
            return length;
        }
        if (row == 3 && col < 8) {
            snprintf(buf, buf_size, "%-6s%s,%s", reg_mn[col],
                     reg_name_6309[post >> 4], reg_name_6309[post & 0x0F]);
            return length + 1;
        }
        if (row == 3 && col < 0xC) {
            snprintf(buf, buf_size, "%s", push_mn[col - 8]);
            return length;
        }
        if ((row == 4 || (row == 5 && col != 0x0 && col != 0x7 && col != 0x8)) &&
            col != 0xE && mnemonics_00[col][0] != '?') {
            snprintf(buf, buf_size, "%s%c", mnemonics_00[col], row == 4 ? 'D' : 'W');
            return length;
        }
        if (row >= 8 && row <= 0xB && opcode != 0x87)
            mn = page2_mn[col];
        else if (row >= 0xD && (col == 0xC || col == 0xD))
            mn = col == 0xC ? "LDQ" : "STQ";
    } else {
        if (row == 3 && col < 8) {
            snprintf(buf, buf_size, "%-6s%s,%d,%d,$%02X", bit_mn[col], bit_reg[post >> 6],
                     col == 7 ? post & 7 : (post >> 3) & 7,
                     col == 7 ? (post >> 3) & 7 : post & 7, bus_read8(bus, (uint16_t)(next + 1)));
            return length + 2;
        }
        if (row == 3 && col < 0xC) {
            /* The CPU traps other registers */
            bool legal = (post >> 4) <= 4 && (post & 0x0F) <= 4;
            snprintf(buf, buf_size, tfm_format[col - 8],
                     legal ? reg_name_6309[post >> 4] : "?",
                     legal ? reg_name_6309[post & 0x0F] : "?");
            return length + 1;
        }
        if (row == 4 || row == 5) {
            if (col == 0x3 || col == 0xA || col == 0xC || col == 0xD || col == 0xF) {
                snprintf(buf, buf_size, "%s%c", mnemonics_00[col], row == 4 ? 'E' : 'F');
                return length;
            }
        }
        if (opcode == 0x3C || opcode == 0x3D) {
            mn = opcode == 0x3C ? "BITMD" : "LDMD";
            mode = 0;
            imm_size = 1;
        } else if (row >= 8 && row <= 0xB && col >= 0xD) {
            mn = col == 0xD ? "DIVD" : col == 0xE ? "DIVQ" : "MULD";
            imm_size = col == 0xD ? 1 : 2;
        } else if (row >= 8 && page3_mn[col] && opcode != 0x87 && opcode != 0xC7) {
            snprintf(name, sizeof(name), "%s%c", page3_mn[col], row <= 0xB ? 'E' : 'F');
            mn = name;
            imm_size = 1;
        }
    }

    if (!mn)
        return 0;
    int pos = snprintf(buf, buf_size, "%-6s", mn);
    return length + disasm_operand(bus, next, mode, imm_size, buf, buf_size, pos);
}

int disasm_instruction(bus_t *bus, bool is_6309, uint16_t addr, char *buf, int buf_size) {
    if (is_6309) {
        int length = disasm_6309(bus, addr, buf, buf_size);
        if (length > 0)
            return length;
    }

    uint8_t opcode = bus_read8(bus, addr);
    int bytes = 1;
    int pos = 0;

    /* Page 2 ($10) */
    if (opcode == 0x10) {
        uint8_t op2 = bus_read8(bus, (uint16_t)(addr + 1));
        bytes = 2;

        if ((op2 & 0xF0) == 0x20) {
            /* LBRA-type long branches */
            int16_t off = (int16_t)bus_read16(bus, (uint16_t)(addr + 2));
            bytes = 4;
            uint16_t target = (uint16_t)(addr + bytes + off);
            snprintf(buf, buf_size, "%-6s$%04X", lbranch_mn[op2 & 0x0F], target);
            return bytes;
        }

        const char *mn = NULL;
        int op_lo = op2 & 0x0F;
        int mode_bits = (op2 & 0x30) >> 4;

        /* Determine mnemonic for page 2 */
        if (op2 == 0x3F) { snprintf(buf, buf_size, "SWI2"); return 2; }
        else if (op2 < 0x80 || op2 == 0x8F || op2 == 0xCF) mn = NULL;
        else if (op_lo == 0x03 && op2 < 0xC0) mn = "CMPD";
        else if (op_lo == 0x0C && op2 < 0xC0) mn = "CMPY";
        else if (op_lo == 0x0E && op2 < 0xC0) mn = "LDY";
        else if (op_lo == 0x0F && op2 < 0xC0) mn = "STY";
        else if (op2 == 0xCE || op2 == 0xDE || op2 == 0xEE || op2 == 0xFE) { mn = "LDS"; }
        else if (op2 == 0xDF || op2 == 0xEF || op2 == 0xFF) { mn = "STS"; }

        if (mn) {
            /* Re-derive mode_bits correctly */
            if (op2 >= 0xC0) mode_bits = (op2 >> 4) & 0x03;  /* C=0(imm for LD), D=1, E=2, F=3 */
            else mode_bits = (op2 >> 4) & 0x03; /* 8=0, 9=1, A=2, B=3 */

            pos = snprintf(buf, buf_size, "%-6s", mn);
            bool is_16bit = (op_lo == 0x03 || op_lo == 0x0C || op_lo == 0x0E || mn[0] == 'L');
            bool is_store = (op_lo == 0x0F || (mn[0] == 'S' && mn[1] == 'T'));

            switch (mode_bits) {
            case 0: /* immediate */
                if (!is_store) {
                    if (is_16bit) {
                        uint16_t val = bus_read16(bus, (uint16_t)(addr + 2));
                        snprintf(buf + pos, buf_size - pos, "#$%04X", val);
                        bytes = 4;
                    } else {
                        snprintf(buf + pos, buf_size - pos, "#$%02X", bus_read8(bus, (uint16_t)(addr + 2)));
                        bytes = 3;
                    }
                }
                break;
            case 1: /* direct */
                snprintf(buf + pos, buf_size - pos, "$%02X", bus_read8(bus, (uint16_t)(addr + 2)));
                bytes = 3;
                break;
            case 2: /* indexed */
                bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 2), buf, buf_size, pos);
                break;
            case 3: /* extended */
                snprintf(buf + pos, buf_size - pos, "$%04X", bus_read16(bus, (uint16_t)(addr + 2)));
                bytes = 4;
                break;
            }
            return bytes;
        }

        snprintf(buf, buf_size, "???  ($10 $%02X)", op2);
        return 2;
    }

    /* Page 3 ($11) */
    if (opcode == 0x11) {
        uint8_t op2 = bus_read8(bus, (uint16_t)(addr + 1));
        bytes = 2;

        const char *mn = NULL;
        if ((op2 & 0xCF) == 0x83) mn = "CMPU";
        else if ((op2 & 0xCF) == 0x8C) mn = "CMPS";
        else if (op2 == 0x3F) { snprintf(buf, buf_size, "SWI3"); return 2; }

        if (mn) {
            int mode_bits = (op2 >> 4) & 0x03;
            pos = snprintf(buf, buf_size, "%-6s", mn);
            switch (mode_bits) {
            case 0:
                snprintf(buf + pos, buf_size - pos, "#$%04X", bus_read16(bus, (uint16_t)(addr + 2)));
                bytes = 4; break;
            case 1:
                snprintf(buf + pos, buf_size - pos, "$%02X", bus_read8(bus, (uint16_t)(addr + 2)));
                bytes = 3; break;
            case 2:
                bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 2), buf, buf_size, pos);
                break;
            case 3:
                snprintf(buf + pos, buf_size - pos, "$%04X", bus_read16(bus, (uint16_t)(addr + 2)));
                bytes = 4; break;
            }
            return bytes;
        }

        snprintf(buf, buf_size, "???  ($11 $%02X)", op2);
        return 2;
    }

    /* ---- Page 0 ---- */

    /* Stores have no immediate mode. The CPU skips one byte for these. */
    if (opcode == 0x87 || opcode == 0x8F || opcode == 0xC7 || opcode == 0xCD || opcode == 0xCF) {
        snprintf(buf, buf_size, "???  ($%02X)", opcode);
        return 1;
    }

    /* 0x00-0x0F: direct unary ops */
    if (opcode <= 0x0F) {
        if (opcode == 0x0E) { /* JMP */
            snprintf(buf, buf_size, "%-6s$%02X", "JMP", bus_read8(bus, (uint16_t)(addr + 1)));
            return 2;
        }
        if (mnemonics_00[opcode][0] == '?') {
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
            return 1;
        }
        pos = snprintf(buf, buf_size, "%-6s$%02X", mnemonics_00[opcode], bus_read8(bus, (uint16_t)(addr + 1)));
        (void)pos;
        return 2;
    }

    /* 0x10, 0x11 handled above */

    /* 0x12-0x1F: misc */
    if (opcode >= 0x12 && opcode <= 0x1F) {
        switch (opcode) {
        case 0x12: snprintf(buf, buf_size, "NOP"); return 1;
        case 0x13: snprintf(buf, buf_size, "SYNC"); return 1;
        case 0x16: {
            int16_t off = (int16_t)bus_read16(bus, (uint16_t)(addr + 1));
            snprintf(buf, buf_size, "%-6s$%04X", "LBRA", (uint16_t)(addr + 3 + off));
            return 3;
        }
        case 0x17: {
            int16_t off = (int16_t)bus_read16(bus, (uint16_t)(addr + 1));
            snprintf(buf, buf_size, "%-6s$%04X", "LBSR", (uint16_t)(addr + 3 + off));
            return 3;
        }
        case 0x19: snprintf(buf, buf_size, "DAA"); return 1;
        case 0x1A: snprintf(buf, buf_size, "%-6s#$%02X", "ORCC", bus_read8(bus, (uint16_t)(addr + 1))); return 2;
        case 0x1C: snprintf(buf, buf_size, "%-6s#$%02X", "ANDCC", bus_read8(bus, (uint16_t)(addr + 1))); return 2;
        case 0x1D: snprintf(buf, buf_size, "SEX"); return 1;
        case 0x1E: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            snprintf(buf, buf_size, "%-6s%s,%s", "EXG", tfr_reg_name(pb >> 4), tfr_reg_name(pb & 0x0F));
            return 2;
        }
        case 0x1F: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            snprintf(buf, buf_size, "%-6s%s,%s", "TFR", tfr_reg_name(pb >> 4), tfr_reg_name(pb & 0x0F));
            return 2;
        }
        default:
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
            return 1;
        }
    }

    /* 0x20-0x2F: short branches */
    if (opcode >= 0x20 && opcode <= 0x2F) {
        int8_t off = (int8_t)bus_read8(bus, (uint16_t)(addr + 1));
        uint16_t target = (uint16_t)(addr + 2 + off);
        if (opcode == 0x8D) /* BSR */
            snprintf(buf, buf_size, "%-6s$%04X", "BSR", target);
        else
            snprintf(buf, buf_size, "%-6s$%04X", branch_mn[opcode & 0x0F], target);
        return 2;
    }

    /* 0x30-0x3F: misc */
    if (opcode >= 0x30 && opcode <= 0x3F) {
        switch (opcode) {
        case 0x30: pos = snprintf(buf, buf_size, "%-6s", "LEAX"); bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos); return bytes;
        case 0x31: pos = snprintf(buf, buf_size, "%-6s", "LEAY"); bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos); return bytes;
        case 0x32: pos = snprintf(buf, buf_size, "%-6s", "LEAS"); bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos); return bytes;
        case 0x33: pos = snprintf(buf, buf_size, "%-6s", "LEAU"); bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos); return bytes;
        case 0x34: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            char regs[64]; format_push_regs(pb, true, regs, sizeof(regs));
            snprintf(buf, buf_size, "%-6s%s", "PSHS", regs);
            return 2;
        }
        case 0x35: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            char regs[64]; format_push_regs(pb, true, regs, sizeof(regs));
            snprintf(buf, buf_size, "%-6s%s", "PULS", regs);
            return 2;
        }
        case 0x36: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            char regs[64]; format_push_regs(pb, false, regs, sizeof(regs));
            snprintf(buf, buf_size, "%-6s%s", "PSHU", regs);
            return 2;
        }
        case 0x37: {
            uint8_t pb = bus_read8(bus, (uint16_t)(addr + 1));
            char regs[64]; format_push_regs(pb, false, regs, sizeof(regs));
            snprintf(buf, buf_size, "%-6s%s", "PULU", regs);
            return 2;
        }
        case 0x39: snprintf(buf, buf_size, "RTS"); return 1;
        case 0x3A: snprintf(buf, buf_size, "ABX"); return 1;
        case 0x3B: snprintf(buf, buf_size, "RTI"); return 1;
        case 0x3C: snprintf(buf, buf_size, "%-6s#$%02X", "CWAI", bus_read8(bus, (uint16_t)(addr + 1))); return 2;
        case 0x3D: snprintf(buf, buf_size, "MUL"); return 1;
        case 0x3F: snprintf(buf, buf_size, "SWI"); return 1;
        default:
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
            return 1;
        }
    }

    /* 0x40-0x4F: inherent A */
    if (opcode >= 0x40 && opcode <= 0x4F) {
        int idx = opcode - 0x40;
        if (idx != 0x0E && mnemonics_00[idx][0] != '?') /* no JMP */
            snprintf(buf, buf_size, "%sA", mnemonics_00[idx]);
        else
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
        return 1;
    }

    /* 0x50-0x5F: inherent B */
    if (opcode >= 0x50 && opcode <= 0x5F) {
        int idx = opcode - 0x50;
        if (idx != 0x0E && mnemonics_00[idx][0] != '?') /* no JMP */
            snprintf(buf, buf_size, "%sB", mnemonics_00[idx]);
        else
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
        return 1;
    }

    /* 0x60-0x6F: indexed unary */
    if (opcode >= 0x60 && opcode <= 0x6F) {
        int idx = opcode - 0x60;
        if (idx < 16 && mnemonics_00[idx][0] != '?') {
            pos = snprintf(buf, buf_size, "%-6s", mnemonics_00[idx]);
            bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos);
        } else {
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
        }
        return bytes;
    }

    /* 0x70-0x7F: extended unary */
    if (opcode >= 0x70 && opcode <= 0x7F) {
        int idx = opcode - 0x70;
        if (idx < 16 && mnemonics_00[idx][0] != '?')
            snprintf(buf, buf_size, "%-6s$%04X", mnemonics_00[idx], bus_read16(bus, (uint16_t)(addr + 1)));
        else {
            snprintf(buf, buf_size, "???  ($%02X)", opcode);
            return 1;
        }
        return 3;
    }

    /* 0x80-0xBF: A-group ALU */
    if (opcode >= 0x80 && opcode <= 0xBF) {
        int alu_idx = opcode & 0x0F;
        int mode_bits = (opcode >> 4) & 0x03; /* 8=0(imm), 9=1(dir), A=2(idx), B=3(ext) */
        const char *mn = alu_a_mn[alu_idx];

        /* BSR special case at 0x8D */
        if (opcode == 0x8D) {
            int8_t off = (int8_t)bus_read8(bus, (uint16_t)(addr + 1));
            snprintf(buf, buf_size, "%-6s$%04X", "BSR", (uint16_t)(addr + 2 + off));
            return 2;
        }

        /* JSR at 0x9D/0xAD/0xBD */
        if (alu_idx == 0x0D && mode_bits > 0) {
            mn = "JSR";
        }

        pos = snprintf(buf, buf_size, "%-6s", mn);
        bool is_16bit = (alu_idx == 0x03 || alu_idx == 0x0C || alu_idx == 0x0E); /* SUBD, CMPX, LDX */
        bool is_store = (alu_idx == 0x07 || alu_idx == 0x0F); /* STA, STX */

        switch (mode_bits) {
        case 0: /* immediate */
            if (!is_store) {
                if (is_16bit) {
                    snprintf(buf + pos, buf_size - pos, "#$%04X", bus_read16(bus, (uint16_t)(addr + 1)));
                    return 3;
                } else {
                    snprintf(buf + pos, buf_size - pos, "#$%02X", bus_read8(bus, (uint16_t)(addr + 1)));
                    return 2;
                }
            }
            break;
        case 1: /* direct */
            snprintf(buf + pos, buf_size - pos, "$%02X", bus_read8(bus, (uint16_t)(addr + 1)));
            return 2;
        case 2: /* indexed */
            bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos);
            return bytes;
        case 3: /* extended */
            snprintf(buf + pos, buf_size - pos, "$%04X", bus_read16(bus, (uint16_t)(addr + 1)));
            return 3;
        }
        return bytes;
    }

    /* 0xC0-0xFF: B-group ALU */
    if (opcode >= 0xC0) {
        int alu_idx = opcode & 0x0F;
        int mode_bits = (opcode >> 4) & 0x03; /* C=0, D=1, E=2, F=3 */
        const char *mn = alu_b_mn[alu_idx];
        bool is_16bit = (alu_idx == 0x03 || alu_idx == 0x0C || alu_idx == 0x0E); /* ADDD, LDD, LDU */
        bool is_store = (alu_idx == 0x07 || alu_idx == 0x0D || alu_idx == 0x0F); /* STB, STD, STU */

        pos = snprintf(buf, buf_size, "%-6s", mn);

        switch (mode_bits) {
        case 0: /* immediate */
            if (!is_store) {
                if (is_16bit) {
                    snprintf(buf + pos, buf_size - pos, "#$%04X", bus_read16(bus, (uint16_t)(addr + 1)));
                    return 3;
                } else {
                    snprintf(buf + pos, buf_size - pos, "#$%02X", bus_read8(bus, (uint16_t)(addr + 1)));
                    return 2;
                }
            }
            break;
        case 1: /* direct */
            snprintf(buf + pos, buf_size - pos, "$%02X", bus_read8(bus, (uint16_t)(addr + 1)));
            return 2;
        case 2: /* indexed */
            bytes += disasm_indexed(bus, is_6309, (uint16_t)(addr + 1), buf, buf_size, pos);
            return bytes;
        case 3: /* extended */
            snprintf(buf + pos, buf_size - pos, "$%04X", bus_read16(bus, (uint16_t)(addr + 1)));
            return 3;
        }
        return bytes;
    }

    snprintf(buf, buf_size, "???  ($%02X)", opcode);
    return 1;
}

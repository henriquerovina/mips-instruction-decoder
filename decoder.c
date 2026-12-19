#include <stdio.h>
#include <stdint.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

/* ---------- Decoding ---------- */

typedef enum { TYPE_R, TYPE_I, TYPE_J } InstrType;

typedef struct {
    uint32_t op, rs, rt, rd, shamt, funct;
    uint32_t imm;      /* 16-bit immediate, zero-extended */
    uint32_t target;   /* 26-bit jump field */
    InstrType type;

    /* Classes used for the percentage statistics */
    int is_load, is_store, is_arith;
    int is_ctrl;       /* branch or jump: next PC tells us if it was taken */

    /* Register traffic (writes to $0 are counted, as in the original spec) */
    int nreads;
    uint32_t reads[2];
    int has_write;
    uint32_t write;
} Decoded;

static void add_read(Decoded *d, uint32_t reg) { d->reads[d->nreads++] = reg; }
static void set_write(Decoded *d, uint32_t reg) { d->has_write = 1; d->write = reg; }

static void decode_rtype(Decoded *d) {
    uint32_t f = d->funct;

    d->is_arith = (f >= 0x20 && f <= 0x27) || f == 0x2A || f == 0x2B;

    switch (f) {
        case 0x00: case 0x02: case 0x03:            /* sll, srl, sra */
            add_read(d, d->rt); set_write(d, d->rd); break;
        case 0x08:                                  /* jr */
            add_read(d, d->rs); d->is_ctrl = 1; break;
        case 0x09:                                  /* jalr */
            add_read(d, d->rs); set_write(d, d->rd); d->is_ctrl = 1; break;
        case 0x0C: case 0x0D:                       /* syscall, break */
            break;
        case 0x10: case 0x12:                       /* mfhi, mflo */
            set_write(d, d->rd); break;
        case 0x11: case 0x13:                       /* mthi, mtlo */
            add_read(d, d->rs); break;
        case 0x18: case 0x19: case 0x1A: case 0x1B: /* mult, multu, div, divu */
            add_read(d, d->rs); add_read(d, d->rt); break;
        default:                                    /* sllv/srlv/srav, add, sub, and, slt, ... */
            add_read(d, d->rs); add_read(d, d->rt); set_write(d, d->rd); break;
    }
}

static void decode_itype(Decoded *d) {
    switch (d->op) {
        case 0x04: case 0x05:                       /* beq, bne */
            add_read(d, d->rs); add_read(d, d->rt); d->is_ctrl = 1; break;
        case 0x06: case 0x07:                       /* blez, bgtz */
            add_read(d, d->rs); d->is_ctrl = 1; break;
        case 0x01:                                  /* REGIMM: bltz, bgez, bltzal, bgezal */
            add_read(d, d->rs); d->is_ctrl = 1;
            if (d->rt >= 0x10 && d->rt <= 0x13) set_write(d, 31);
            break;

        case 0x08: case 0x09: case 0x0A: case 0x0B: /* addi, addiu, slti, sltiu */
        case 0x0C: case 0x0D: case 0x0E:            /* andi, ori, xori */
            d->is_arith = 1;
            add_read(d, d->rs); set_write(d, d->rt); break;
        case 0x0F:                                  /* lui */
            set_write(d, d->rt); break;

        case 0x20: case 0x21: case 0x23: case 0x24: case 0x25: /* lb, lh, lw, lbu, lhu */
            d->is_load = 1;
            add_read(d, d->rs); set_write(d, d->rt); break;
        case 0x22: case 0x26:                       /* lwl, lwr (merge into rt) */
            add_read(d, d->rs); add_read(d, d->rt); set_write(d, d->rt); break;
        case 0x30:                                  /* ll */
            add_read(d, d->rs); set_write(d, d->rt); break;

        case 0x28: case 0x29: case 0x2B:            /* sb, sh, sw */
            d->is_store = 1;
            add_read(d, d->rs); add_read(d, d->rt); break;
        case 0x2A: case 0x2E:                       /* swl, swr */
            add_read(d, d->rs); add_read(d, d->rt); break;
        case 0x38:                                  /* sc (writes success flag to rt) */
            add_read(d, d->rs); add_read(d, d->rt); set_write(d, d->rt); break;

        default:                                    /* coprocessor / unknown: no GPR traffic */
            break;
    }
}

static Decoded decode(uint32_t instr) {
    Decoded d = {0};
    d.op     = (instr >> 26) & 0x3F;
    d.rs     = (instr >> 21) & 0x1F;
    d.rt     = (instr >> 16) & 0x1F;
    d.rd     = (instr >> 11) & 0x1F;
    d.shamt  = (instr >> 6)  & 0x1F;
    d.funct  = instr & 0x3F;
    d.imm    = instr & 0xFFFF;
    d.target = instr & 0x03FFFFFF;

    if (d.op == 0) {
        d.type = TYPE_R;
        decode_rtype(&d);
    } else if (d.op == 2 || d.op == 3) {
        d.type = TYPE_J;
        d.is_ctrl = 1;
        if (d.op == 3) set_write(&d, 31);           /* jal writes $ra */
    } else {
        d.type = TYPE_I;
        decode_itype(&d);
    }
    return d;
}

/* ---------- Explain mode (--explain) ---------- */

static const char *rtype_name(uint32_t f) {
    switch (f) {
        case 0x00: return "sll";   case 0x02: return "srl";   case 0x03: return "sra";
        case 0x04: return "sllv";  case 0x06: return "srlv";  case 0x07: return "srav";
        case 0x08: return "jr";    case 0x09: return "jalr";
        case 0x0C: return "syscall"; case 0x0D: return "break";
        case 0x10: return "mfhi";  case 0x11: return "mthi";
        case 0x12: return "mflo";  case 0x13: return "mtlo";
        case 0x18: return "mult";  case 0x19: return "multu";
        case 0x1A: return "div";   case 0x1B: return "divu";
        case 0x20: return "add";   case 0x21: return "addu";
        case 0x22: return "sub";   case 0x23: return "subu";
        case 0x24: return "and";   case 0x25: return "or";
        case 0x26: return "xor";   case 0x27: return "nor";
        case 0x2A: return "slt";   case 0x2B: return "sltu";
        default:   return NULL;
    }
}

static const char *itype_name(uint32_t op) {
    switch (op) {
        case 0x04: return "beq";   case 0x05: return "bne";
        case 0x06: return "blez";  case 0x07: return "bgtz";
        case 0x08: return "addi";  case 0x09: return "addiu";
        case 0x0A: return "slti";  case 0x0B: return "sltiu";
        case 0x0C: return "andi";  case 0x0D: return "ori";   case 0x0E: return "xori";
        case 0x0F: return "lui";
        case 0x20: return "lb";    case 0x21: return "lh";    case 0x22: return "lwl";
        case 0x23: return "lw";    case 0x24: return "lbu";   case 0x25: return "lhu";
        case 0x26: return "lwr";
        case 0x28: return "sb";    case 0x29: return "sh";    case 0x2A: return "swl";
        case 0x2B: return "sw";    case 0x2E: return "swr";
        case 0x30: return "ll";    case 0x38: return "sc";
        default:   return NULL;
    }
}

static const char *regimm_name(uint32_t rt) {
    switch (rt) {
        case 0x00: return "bltz";   case 0x01: return "bgez";
        case 0x10: return "bltzal"; case 0x11: return "bgezal";
        default:   return NULL;
    }
}

/* Assembly text for one instruction, e.g. "add $2, $2, $3". */
static void mnemonic(const Decoded *d, uint32_t pc, char *buf, size_t n) {
    int32_t simm = (int16_t)d->imm;
    uint32_t btarget = pc + 4 + (uint32_t)(simm * 4);
    const char *name;

    if (d->type == TYPE_J) {
        uint32_t addr = ((pc + 4) & 0xF0000000u) | (d->target << 2);
        snprintf(buf, n, "%s 0x%08X", d->op == 2 ? "j" : "jal", addr);
        return;
    }

    if (d->type == TYPE_R) {
        if (d->funct == 0 && d->rs == 0 && d->rt == 0 && d->rd == 0 && d->shamt == 0) {
            snprintf(buf, n, "nop");
            return;
        }
        name = rtype_name(d->funct);
        if (!name) { snprintf(buf, n, "unknown (R-type funct 0x%02X)", d->funct); return; }
        switch (d->funct) {
            case 0x00: case 0x02: case 0x03:
                snprintf(buf, n, "%s $%u, $%u, %u", name, d->rd, d->rt, d->shamt); break;
            case 0x04: case 0x06: case 0x07:
                snprintf(buf, n, "%s $%u, $%u, $%u", name, d->rd, d->rt, d->rs); break;
            case 0x08: case 0x11: case 0x13:
                snprintf(buf, n, "%s $%u", name, d->rs); break;
            case 0x09:
                snprintf(buf, n, "%s $%u, $%u", name, d->rd, d->rs); break;
            case 0x0C: case 0x0D:
                snprintf(buf, n, "%s", name); break;
            case 0x10: case 0x12:
                snprintf(buf, n, "%s $%u", name, d->rd); break;
            case 0x18: case 0x19: case 0x1A: case 0x1B:
                snprintf(buf, n, "%s $%u, $%u", name, d->rs, d->rt); break;
            default:
                snprintf(buf, n, "%s $%u, $%u, $%u", name, d->rd, d->rs, d->rt); break;
        }
        return;
    }

    if (d->op == 0x01) {
        name = regimm_name(d->rt);
        if (!name) { snprintf(buf, n, "unknown (REGIMM rt 0x%02X)", d->rt); return; }
        snprintf(buf, n, "%s $%u, 0x%08X", name, d->rs, btarget);
        return;
    }

    name = itype_name(d->op);
    if (!name) { snprintf(buf, n, "unknown (opcode 0x%02X)", d->op); return; }
    switch (d->op) {
        case 0x04: case 0x05:
            snprintf(buf, n, "%s $%u, $%u, 0x%08X", name, d->rs, d->rt, btarget); break;
        case 0x06: case 0x07:
            snprintf(buf, n, "%s $%u, 0x%08X", name, d->rs, btarget); break;
        case 0x08: case 0x09: case 0x0A: case 0x0B:
            snprintf(buf, n, "%s $%u, $%u, %d", name, d->rt, d->rs, simm); break;
        case 0x0C: case 0x0D: case 0x0E:
            snprintf(buf, n, "%s $%u, $%u, 0x%X", name, d->rt, d->rs, d->imm); break;
        case 0x0F:
            snprintf(buf, n, "%s $%u, 0x%X", name, d->rt, d->imm); break;
        default:  /* loads and stores */
            snprintf(buf, n, "%s $%u, %d($%u)", name, d->rt, simm, d->rs); break;
    }
}

/* Writes the low `width` bits of `value` as binary, most significant first. */
static char *bits(char *dst, uint32_t value, int width) {
    for (int i = 0; i < width; i++) dst[i] = ((value >> (width - 1 - i)) & 1) ? '1' : '0';
    dst[width] = '\0';
    return dst;
}

static void explain(FILE *f, uint32_t pc, uint32_t instr, const Decoded *d) {
    char text[64], b1[40], b2[40], b3[40], b4[40], b5[40], b6[40];

    mnemonic(d, pc, text, sizeof text);
    fprintf(f, "0x%08X  %08X  %s\n", pc, instr, text);

    bits(b1, d->op, 6);
    if (d->type == TYPE_R) {
        fprintf(f, "    R-type   opcode=0x%02X rs=%u rt=%u rd=%u shamt=%u funct=0x%02X\n",
                d->op, d->rs, d->rt, d->rd, d->shamt, d->funct);
        fprintf(f, "    bits     %s %s %s %s %s %s\n", b1, bits(b2, d->rs, 5), bits(b3, d->rt, 5),
                bits(b4, d->rd, 5), bits(b5, d->shamt, 5), bits(b6, d->funct, 6));
    } else if (d->type == TYPE_I) {
        fprintf(f, "    I-type   opcode=0x%02X rs=%u rt=%u imm=0x%04X (%d)\n",
                d->op, d->rs, d->rt, d->imm, (int)(int16_t)d->imm);
        fprintf(f, "    bits     %s %s %s %s\n", b1, bits(b2, d->rs, 5), bits(b3, d->rt, 5),
                bits(b4, d->imm, 16));
    } else {
        fprintf(f, "    J-type   opcode=0x%02X target=0x%07X\n", d->op, d->target);
        fprintf(f, "    bits     %s %s\n", b1, bits(b2, d->target, 26));
    }

    const char *cls = d->is_load ? "load" : d->is_store ? "store" : d->is_arith ? "arithmetic"
                    : d->is_ctrl ? "branch/jump" : "other";
    fprintf(f, "    class    %s\n", cls);

    fprintf(f, "    reads   ");
    if (d->nreads == 0) fprintf(f, " none");
    for (int i = 0; i < d->nreads; i++) fprintf(f, " $%u", d->reads[i]);
    fprintf(f, "\n    writes  ");
    if (d->has_write) fprintf(f, " $%u\n", d->write); else fprintf(f, " none\n");
}

static void explain_outcome(FILE *f, uint32_t prev_pc, uint32_t pc, int known) {
    uint32_t fallthrough = prev_pc + 4;
    if (!known)
        fprintf(f, "    outcome  unknown (end of trace)\n");
    else if (pc == fallthrough)
        fprintf(f, "    outcome  not taken: next PC 0x%08X is PC+4\n", pc);
    else if (pc > fallthrough)
        fprintf(f, "    outcome  taken forward: next PC 0x%08X is past PC+4 (0x%08X)\n", pc, fallthrough);
    else
        fprintf(f, "    outcome  taken backward: next PC 0x%08X is before PC+4 (0x%08X)\n", pc, fallthrough);
}

/* ---------- Statistics ---------- */

static double pct(uint32_t part, uint32_t total) {
    return total ? part * 100.0 / total : 0.0;
}

static void usage(const char *prog) {
    fprintf(stderr,
        "Usage: %s [--explain] [trace_file] [stats_file]\n"
        "       %s --decode [--pc ADDR] WORD [WORD...]\n"
        "  trace_file   input trace of '<PC> <instruction>' hex pairs (default trace.txt)\n"
        "  stats_file   output statistics (default statistics.txt)\n"
        "  --explain    also print each instruction's fields, bits, registers and branch outcome\n"
        "  --decode     explain one or more hex instruction words and exit (no trace needed)\n"
        "  --pc ADDR    address of the first --decode word, used for branch/jump targets (default 0)\n",
        prog, prog);
}

/* Parses a hex word with an optional 0x prefix; returns 1 on success. */
static int parse_hex32(const char *s, uint32_t *out) {
    char *end;
    if (!isxdigit((unsigned char)s[0])) return 0;
    unsigned long long v = strtoull(s, &end, 16);
    if (*end != '\0' || v > 0xFFFFFFFFull) return 0;
    *out = (uint32_t)v;
    return 1;
}

int main(int argc, char **argv) {
    const char *pos[argc > 0 ? argc : 1];
    int npos = 0, explain_mode = 0, decode_mode = 0, have_pc = 0;
    uint32_t base_pc = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--explain") == 0 || strcmp(argv[i], "-e") == 0) {
            explain_mode = 1;
        } else if (strcmp(argv[i], "--decode") == 0 || strcmp(argv[i], "-d") == 0) {
            decode_mode = 1;
        } else if (strcmp(argv[i], "--pc") == 0) {
            if (i + 1 >= argc || !parse_hex32(argv[i + 1], &base_pc)) {
                fprintf(stderr, "--pc needs a hex address, e.g. --pc 0x00400000\n");
                return 2;
            }
            have_pc = 1;
            i++;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            usage(argv[0]);
            return 0;
        } else if (argv[i][0] == '-' && argv[i][1] != '\0') {
            fprintf(stderr, "Unknown option: %s\n", argv[i]);
            usage(argv[0]);
            return 2;
        } else {
            pos[npos++] = argv[i];
        }
    }

    if (have_pc && !decode_mode) {
        fprintf(stderr, "--pc only applies together with --decode\n");
        return 2;
    }

    if (decode_mode) {
        uint32_t words[npos > 0 ? npos : 1];
        if (npos == 0) {
            fprintf(stderr, "--decode needs at least one hex instruction word\n");
            usage(argv[0]);
            return 2;
        }
        for (int i = 0; i < npos; i++) {
            if (!parse_hex32(pos[i], &words[i])) {
                fprintf(stderr, "Not a 32-bit hex word: %s\n", pos[i]);
                return 2;
            }
        }
        for (int i = 0; i < npos; i++) {
            uint32_t pc = base_pc + 4u * (uint32_t)i;
            Decoded d = decode(words[i]);
            if (i > 0) fputc('\n', stdout);
            explain(stdout, pc, words[i], &d);
        }
        return 0;
    }

    if (npos > 2) {
        usage(argv[0]);
        return 2;
    }
    const char *in_path = npos > 0 ? pos[0] : "trace.txt";
    const char *out_path = npos > 1 ? pos[1] : "statistics.txt";

    FILE *in = fopen(in_path, "r");
    FILE *out = fopen(out_path, "w");
    if (!in || !out) {
        fprintf(stderr, "Error opening files.\n");
        return 1;
    }

    uint32_t pc, instr;
    uint32_t prev_pc = 0;
    int prev_is_ctrl = 0;

    uint32_t total = 0, r_type = 0, i_type = 0, j_type = 0;
    uint32_t fwd_taken = 0, bkw_taken = 0, not_taken = 0;
    uint32_t loads = 0, stores = 0, arith = 0;
    uint32_t reg_reads[32] = {0};
    uint32_t reg_writes[32] = {0};

    while (fscanf(in, "%x %x", &pc, &instr) == 2) {
        if (explain_mode && total > 0) {
            if (prev_is_ctrl) explain_outcome(stdout, prev_pc, pc, 1);
            fputc('\n', stdout);
        }
        total++;
        Decoded d = decode(instr);
        if (explain_mode) explain(stdout, pc, instr, &d);

        if (d.type == TYPE_R) r_type++;
        else if (d.type == TYPE_J) j_type++;
        else i_type++;

        loads  += d.is_load;
        stores += d.is_store;
        arith  += d.is_arith;

        for (int i = 0; i < d.nreads; i++) reg_reads[d.reads[i]]++;
        if (d.has_write) reg_writes[d.write]++;

        /* The previous control instruction is resolved by this instruction's PC. */
        if (prev_is_ctrl) {
            uint32_t fallthrough = prev_pc + 4;
            if (pc == fallthrough)      not_taken++;
            else if (pc > fallthrough)  fwd_taken++;
            else                        bkw_taken++;
        }

        prev_pc = pc;
        prev_is_ctrl = d.is_ctrl;
    }

    fclose(in);

    if (explain_mode && total > 0) {
        if (prev_is_ctrl) explain_outcome(stdout, prev_pc, 0, 0);
        printf("\nDecoded %u instruction%s; statistics written to %s\n",
               total, total == 1 ? "" : "s", out_path);
    }

    fprintf(out, "insts: %u\n", total);
    fprintf(out, "r-type: %u\n", r_type);
    fprintf(out, "i-type: %u\n", i_type);
    fprintf(out, "j-type: %u\n", j_type);
    fprintf(out, "fwd-taken: %.6f\n", pct(fwd_taken, total));
    fprintf(out, "bkw-taken: %.6f\n", pct(bkw_taken, total));
    fprintf(out, "not-taken: %.6f\n", pct(not_taken, total));
    fprintf(out, "loads: %.6f\n", pct(loads, total));
    fprintf(out, "stores: %.6f\n", pct(stores, total));
    fprintf(out, "arith: %.6f\n", pct(arith, total));

    for (int i = 0; i < 32; i++) {
        fprintf(out, "reg-%d: %u %u\n", i, reg_reads[i], reg_writes[i]);
    }

    fclose(out);
    return 0;
}

#include <stdio.h>
#include <stdint.h>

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

/* ---------- Statistics ---------- */

static double pct(uint32_t part, uint32_t total) {
    return total ? part * 100.0 / total : 0.0;
}

int main(int argc, char **argv) {
    const char *in_path  = argc > 1 ? argv[1] : "trace.txt";
    const char *out_path = argc > 2 ? argv[2] : "statistics.txt";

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
        total++;
        Decoded d = decode(instr);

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

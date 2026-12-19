#!/usr/bin/env python3
"""Generates tests/cases/<name>/{trace,expected}.txt for the extended cases.

The expected output is derived from the per-instruction annotations below
(kind, register reads/writes, load/store/arith/ctrl), written by hand from the
MIPS32 reference -- NOT by running decoder.c. Re-run to regenerate.
"""
import os

def R(rs, rt, rd, sh, f): return (rs << 21) | (rt << 16) | (rd << 11) | (sh << 6) | f
def I(op, rs, rt, imm):   return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)
def J(op, tgt):           return (op << 26) | ((tgt >> 2) & 0x3FFFFFF)

# (pc, word, kind, reads, writes, tags)   kind: R/I/J ; tags: L load, S store, A arith, C ctrl
CASES = {
 "calls": [
  (0x00, J(3, 0x20),            "J", [],     [31], "C"),   # jal 0x20
  (0x20, I(0x09, 29, 29, -8),   "I", [29],   [29], "A"),   # addiu $sp,$sp,-8
  (0x24, R(9, 0, 31, 0, 0x09),  "R", [9],    [31], "C"),   # jalr $31,$9
  (0x40, I(0x01, 0, 0x11, 1),   "I", [0],    [31], "C"),   # bgezal $0,+1  (taken, fwd)
  (0x48, I(0x01, 8, 0x10, 1),   "I", [8],    [31], "C"),   # bltzal $8,+1  (not taken)
  (0x4C, R(31, 0, 0, 0, 0x08),  "R", [31],   [],   "C"),   # jr $31        (taken, bkw)
  (0x04, R(0, 0, 0, 0, 0x21),   "R", [0, 0], [0],  "A"),   # addu $0,$0,$0
 ],
 "muldiv_hilo": [
  (0x00, R(4, 5, 0, 0, 0x18),   "R", [4, 5], [],   ""),    # mult $4,$5
  (0x04, R(0, 0, 6, 0, 0x12),   "R", [],     [6],  ""),    # mflo $6
  (0x08, R(4, 5, 0, 0, 0x1A),   "R", [4, 5], [],   ""),    # div $4,$5
  (0x0C, R(0, 0, 7, 0, 0x10),   "R", [],     [7],  ""),    # mfhi $7
  (0x10, R(6, 0, 0, 0, 0x11),   "R", [6],    [],   ""),    # mthi $6
  (0x14, R(7, 0, 0, 0, 0x13),   "R", [7],    [],   ""),    # mtlo $7
  (0x18, R(0, 0, 0, 0, 0x0C),   "R", [],     [],   ""),    # syscall
 ],
 "mem_unaligned": [
  (0x00, I(0x23, 4, 2, 0),      "I", [4],    [2],  "L"),   # lw  $2,0($4)
  (0x04, I(0x22, 4, 3, 0),      "I", [4, 3], [3],  ""),    # lwl $3,0($4)
  (0x08, I(0x26, 4, 3, 3),      "I", [4, 3], [3],  ""),    # lwr $3,3($4)
  (0x0C, I(0x30, 4, 5, 0),      "I", [4],    [5],  ""),    # ll  $5,0($4)
  (0x10, I(0x2B, 4, 2, 4),      "I", [4, 2], [],   "S"),   # sw  $2,4($4)
  (0x14, I(0x2A, 4, 3, 8),      "I", [4, 3], [],   ""),    # swl $3,8($4)
  (0x18, I(0x2E, 4, 3, 11),     "I", [4, 3], [],   ""),    # swr $3,11($4)
  (0x1C, I(0x38, 4, 5, 0),      "I", [4, 5], [5],  ""),    # sc  $5,0($4)
  (0x20, I(0x28, 4, 6, 12),     "I", [4, 6], [],   "S"),   # sb  $6,12($4)
  (0x24, I(0x20, 4, 7, 12),     "I", [4],    [7],  "L"),   # lb  $7,12($4)
 ],
 "branches_cop_alu": [
  (0x00, I(0x04, 1, 2, 2),      "I", [1, 2], [],   "C"),   # beq  $1,$2,+2 (taken, fwd)
  (0x0C, I(0x06, 3, 0, 1),      "I", [3],    [],   "C"),   # blez $3,+1    (not taken)
  (0x10, I(0x07, 4, 0, 3),      "I", [4],    [],   "C"),   # bgtz $4,+3    (taken, fwd)
  (0x20, 0x46000000,            "I", [],     [],   ""),    # cop1 (unknown to GPR stats)
  (0x24, I(0x0D, 6, 5, 0xFF),   "I", [6],    [5],  "A"),   # ori  $5,$6,0xFF
  (0x28, I(0x0A, 5, 7, -1),     "I", [5],    [7],  "A"),   # slti $7,$5,-1
  (0x2C, R(9, 10, 8, 0, 0x2B),  "R", [9, 10],[8],  "A"),   # sltu $8,$9,$10
 ],
}

root = os.path.join(os.path.dirname(os.path.abspath(__file__)), "cases")
for name, prog in CASES.items():
    d = os.path.join(root, name); os.makedirs(d, exist_ok=True)
    open(os.path.join(d, "trace.txt"), "w").write(
        "".join(f"{pc:08X} {w:08X}\n" for pc, w, *_ in prog))
    n = len(prog)
    kinds = [k for _, _, k, *_ in prog]
    fwd = bkw = nt = 0
    for (pc, _, _, _, _, tags), nxt in zip(prog, prog[1:]):
        if "C" in tags:
            if nxt[0] == pc + 4: nt += 1
            elif nxt[0] > pc + 4: fwd += 1
            else: bkw += 1
    reads = [0] * 32; writes = [0] * 32
    for _, _, _, rd, wr, _ in prog:
        for r in rd: reads[r] += 1
        for w in wr: writes[w] += 1
    cnt = lambda t: sum(t in tags for *_, tags in prog)
    p = lambda x: f"{x * 100.0 / n:.6f}"
    out = [f"insts: {n}", f"r-type: {kinds.count('R')}", f"i-type: {kinds.count('I')}",
           f"j-type: {kinds.count('J')}", f"fwd-taken: {p(fwd)}", f"bkw-taken: {p(bkw)}",
           f"not-taken: {p(nt)}", f"loads: {p(cnt('L'))}", f"stores: {p(cnt('S'))}",
           f"arith: {p(cnt('A'))}"]
    out += [f"reg-{i}: {reads[i]} {writes[i]}" for i in range(32)]
    open(os.path.join(d, "expected.txt"), "w").write("\n".join(out) + "\n")


# ---- --explain mnemonic case: expected assembly text written by hand ----
MNEMONICS = [
  (0x00400000, 0x00000000,        "nop"),
  (0x00400004, R(0, 9, 10, 3, 0x00), "sll $10, $9, 3"),
  (0x00400008, R(5, 9, 10, 0, 0x04), "sllv $10, $9, $5"),
  (0x0040000C, R(0, 9, 10, 2, 0x02), "srl $10, $9, 2"),
  (0x00400010, R(0, 9, 10, 1, 0x03), "sra $10, $9, 1"),
  (0x00400014, R(31, 0, 0, 0, 0x08), "jr $31"),
  (0x00400018, R(9, 0, 31, 0, 0x09), "jalr $31, $9"),
  (0x0040001C, R(0, 0, 0, 0, 0x0C),  "syscall"),
  (0x00400020, R(0, 0, 7, 0, 0x10),  "mfhi $7"),
  (0x00400024, R(6, 0, 0, 0, 0x11),  "mthi $6"),
  (0x00400028, R(4, 5, 0, 0, 0x18),  "mult $4, $5"),
  (0x0040002C, R(2, 3, 4, 0, 0x20),  "add $4, $2, $3"),
  (0x00400030, R(9, 10, 8, 0, 0x2B), "sltu $8, $9, $10"),
  (0x00400034, I(0x08, 29, 29, -8),  "addi $29, $29, -8"),
  (0x00400038, I(0x0C, 5, 6, 0xFF),  "andi $6, $5, 0xFF"),
  (0x0040003C, I(0x0F, 0, 8, 0x1001), "lui $8, 0x1001"),
  (0x00400040, I(0x23, 29, 2, -4),   "lw $2, -4($29)"),
  (0x00400044, I(0x28, 4, 6, 12),    "sb $6, 12($4)"),
  (0x00400048, I(0x04, 1, 2, -3),    "beq $1, $2, 0x00400040"),   # 0x4C - 12
  (0x0040004C, I(0x06, 3, 0, 2),     "blez $3, 0x00400058"),      # 0x50 + 8
  (0x00400050, I(0x01, 8, 0, 5),     "bltz $8, 0x00400068"),      # 0x54 + 20
  (0x00400054, I(0x01, 0, 0x11, 1),  "bgezal $0, 0x0040005C"),    # 0x58 + 4
  (0x00400058, J(2, 0x00400100),     "j 0x00400100"),
  (0x10000008, J(3, 0x00400100),     "jal 0x10400100"),           # keeps PC+4 upper bits
  (0x00400060, 0x46000000,           "unknown (opcode 0x11)"),
  (0x00400064, R(0, 0, 0, 0, 0x3F),  "unknown (R-type funct 0x3F)"),
  (0x00400068, I(0x01, 8, 0x07, 1),  "unknown (REGIMM rt 0x07)"),
]
d = os.path.join(root, "explain_mnemonics"); os.makedirs(d, exist_ok=True)
open(os.path.join(d, "trace.txt"), "w").write(
    "".join(f"{pc:08X} {w:08X}\n" for pc, w, _ in MNEMONICS))
open(os.path.join(d, "mnemonics.txt"), "w").write(
    "".join(f"0x{pc:08X}  {w:08X}  {text}\n" for pc, w, text in MNEMONICS))

<div align="center">

# 🖥️ MIPS Instruction Decoder

**See how a MIPS instruction turns from 32 bits into real work, one shift and mask at a time.**

A small terminal program that reads a trace of executed MIPS instructions, decodes each one using only bitwise operations, and reports what the program actually did: instruction mix, branch behavior and register traffic.

[![CI](https://github.com/henriquerovina/mips-instruction-decoder/actions/workflows/ci.yml/badge.svg)](https://github.com/henriquerovina/mips-instruction-decoder/actions/workflows/ci.yml)
![C](https://img.shields.io/badge/C-C99-00599C?logo=c&logoColor=white)
![CMake](https://img.shields.io/badge/build-gcc%20%7C%20CMake-064F8C?logo=cmake&logoColor=white)
![Runs in](https://img.shields.io/badge/runs%20in-the%20terminal-4EAA25?logo=gnubash&logoColor=white)

</div>

---

## 🎯 Why this exists

I started this project while taking a computer architecture class. Assembly and binary encodings felt abstract until I had to write the code that takes a raw 32-bit number like `0x00431020` and works out, by hand, that it means `add $2, $2, $3`.

This program is that exercise made reusable. It is meant to help you understand how assembly code and MIPS work under the hood: where the opcode lives, how registers are encoded, and what a branch looks like in a stream of program counters. Everything is plain C with no libraries doing the work for you, so the whole decode stage fits in one readable file ([decoder.c](decoder.c)).

## 🔍 One instruction, decoded

Take `0x00431020`. A MIPS instruction is 32 bits split into fields, and the decoder pulls each one out with a shift and a mask:

```
 31      26 25    21 20    16 15    11 10     6 5      0
┌──────────┬────────┬────────┬────────┬────────┬────────┐
│  opcode  │   rs   │   rt   │   rd   │ shamt  │ funct  │   R-type
│  000000  │ 00010  │ 00011  │ 00010  │ 00000  │ 100000 │
└──────────┴────────┴────────┴────────┴────────┴────────┘
```

```c
op    = (instr >> 26) & 0x3F;   // 0x00 → R-type, look at funct
rs    = (instr >> 21) & 0x1F;   // 2
rt    = (instr >> 16) & 0x1F;   // 3
rd    = (instr >> 11) & 0x1F;   // 2
funct =  instr        & 0x3F;   // 0x20 → add
```

So this is `add $2, $2, $3`: it reads `$2` and `$3` and writes `$2`. The decoder records exactly that in its register statistics. The same walkthrough for three more instructions is in [manual_proof.txt](manual_proof.txt).

I-type instructions swap the last three fields for a 16-bit immediate, and J-type instructions use a 26-bit jump target:

| Type | Layout (high bit to low bit) | Examples |
| --- | --- | --- |
| **R** | `opcode(6) rs(5) rt(5) rd(5) shamt(5) funct(6)` | `add`, `sll`, `jr`, `mult` |
| **I** | `opcode(6) rs(5) rt(5) immediate(16)` | `addi`, `lw`, `sw`, `beq`, `lui` |
| **J** | `opcode(6) target(26)` | `j`, `jal` |

## ✨ What it does

| Feature | What you get |
| --- | --- |
| **Bitwise-only decoding** | Opcode, funct, `rs`, `rt`, `rd`, shamt, immediate and jump target extracted with shifts and masks, never string parsing. |
| **Explain mode** | `--explain` prints every instruction as assembly, then its fields, raw bits, registers touched and branch outcome. |
| **Decode one word** | `--decode 0x00431020` explains a single instruction without needing a trace file. |
| **Instruction mix** | How many R-type, I-type and J-type instructions the trace contained. |
| **Load, store and arithmetic share** | The percentage of the trace that touched memory or did arithmetic. |
| **Branch behavior** | Each branch or jump classed as forward taken, backward taken or not taken, by comparing it to the next PC in the trace. |
| **Register traffic** | How many times each of the 32 registers was read and written. |
| **Real MIPS semantics** | Shifts read only `rt`, `lui` reads nothing, `jr` writes nothing, `jal` and `bgezal`-style branches write `$31`, `mult`/`div` write no general register. |

## ▶ Quick start

**Prerequisites:** a C compiler (`gcc` or `clang`). CMake is optional.

```bash
gcc -std=c99 -o decoder decoder.c
./decoder                       # reads trace.txt, writes statistics.txt
cat statistics.txt
```

Or pass your own files, and add `--explain` to watch the decoding happen:

```bash
./decoder [--explain] [trace_file] [stats_file]
```

Or skip the trace and decode a single instruction word:

```bash
./decoder --decode 0x00431020
```

With CMake:

```bash
cmake -S . -B build && cmake --build build && ctest --test-dir build
```

### Input: the trace

Each line of `trace.txt` is `<PC> <instruction>` in hex, one executed instruction per line, in the order they ran. The included sample is a tiny program with a not-taken branch, two jumps, a load and a store. The mnemonics on the right are added here for reading and are not part of the file. (The sample's `j` really targets `0x70`, but the next line of the trace is `0x1C`. The trace is hand-made, and the decoder judges branches by the PCs it contains.)

```
00000000 20020005     addi $2, $0, 5
00000004 20030000     addi $3, $0, 0
00000008 00431020     add  $2, $2, $3
0000000C 14600001     bne  $3, $0, +1
00000010 0800001C     j    0x70   (target field 0x1C << 2)
0000001C 8C040000     lw   $4, 0($0)
00000020 AC050004     sw   $5, 4($0)
00000024 08000000     j    0x0
```

### 🔎 Explain mode

`./decoder --explain` prints a walkthrough of the trace to the terminal while it still writes `statistics.txt`. For each instruction you get the assembly, the fields the decoder pulled out, the raw bits grouped by field, what it reads and writes, and for branches and jumps whether the trace shows them taken. Here is the `add` from earlier:

```
0x00000008  00431020  add $2, $2, $3
    R-type   opcode=0x00 rs=2 rt=3 rd=2 shamt=0 funct=0x20
    bits     000000 00010 00011 00010 00000 100000
    class    arithmetic
    reads    $2 $3
    writes   $2
```

and a branch, whose outcome is worked out from the next line of the trace:

```
0x0000000C  14600001  bne $3, $0, 0x00000014
    I-type   opcode=0x05 rs=3 rt=0 imm=0x0001 (1)
    bits     000101 00011 00000 0000000000000001
    class    branch/jump
    reads    $3 $0
    writes   none
    outcome  not taken: next PC 0x00000010 is PC+4
```

Branch targets are shown as absolute addresses (`PC + 4 + offset × 4`). `./decoder --help` lists the options.

### 🔬 Decode a single instruction

Got a hex word from your homework, a textbook or a debugger? `--decode` runs the same explanation on it directly, with no trace file and no `statistics.txt`:

```bash
./decoder --decode 0x8C040000
```

```
0x00000000  8C040000  lw $4, 0($0)
    I-type   opcode=0x23 rs=0 rt=4 imm=0x0000 (0)
    bits     100011 00000 00100 0000000000000000
    class    load
    reads    $0
    writes   $4
```

* Give several words to decode them in order: `./decoder --decode 20020005 00431020` (the `0x` prefix is optional).
* Branch and jump targets depend on where the instruction sits, so add `--pc` to set the address of the first word: `./decoder --decode --pc 0x00400000 0x14600001`. Each further word is 4 bytes after the one before. The default is `0`.
* Anything that is not a 32-bit hex word is rejected with a message and exit code 2.

### Output: `statistics.txt`

```
insts: 8
r-type: 1
i-type: 5
j-type: 2
fwd-taken: 12.500000
bkw-taken: 0.000000
not-taken: 12.500000
loads: 12.500000
stores: 12.500000
arith: 37.500000
reg-0: 5 0
reg-1: 0 0
reg-2: 1 2
reg-3: 2 1
...
```

Each `reg-N` line is `reads writes` for register `$N`. In the sample, `$0` is read 5 times (by the `addi`s, the `bne`, the `lw` and the `sw`) and never written, and `$2` is written twice.

## 🏗 How it works

```mermaid
flowchart LR
    T[trace.txt<br/>PC + instruction] --> R[fscanf<br/>read hex pairs]
    R --> D[decode<br/>shifts and masks]
    D --> S[Decoded struct<br/>fields, class,<br/>reads and writes]
    S --> C[Counters<br/>types, mix, registers]
    R --> B[Branch check<br/>compare with next PC]
    C --> O[statistics.txt]
    B --> O
```

`decode()` turns an instruction word into a `Decoded` struct: the raw fields, its class (load, store, arithmetic, branch or jump) and exactly which registers it reads and writes. The main loop only counts what the struct says, so the MIPS rules live in one place.

## 🧠 Design decisions

| Decision | Reason |
| --- | --- |
| Bitwise operations only | That is the point of the exercise: you see exactly where each field sits in the 32 bits. |
| One `decode()` function and a struct | Per-instruction register rules sit in two small `switch` tables instead of being scattered across helper functions. |
| Branch outcome comes from the next PC | A trace of executed instructions already shows what happened: `PC+4` means not taken, higher means forward, lower means backward. |
| Percentages are shares of all instructions | A simple, consistent denominator. They are not shares of branches only. |
| Explain mode reuses `decode()` | The walkthrough shows exactly what the statistics are built from, so it cannot drift from the real decoding. |
| Optional `argv` paths with defaults | `./decoder` works with no arguments, but any trace can be passed in. |
| Test expectations come from hand-written annotations | They are generated by [tests/gen_cases.py](tests/gen_cases.py) from per-instruction notes taken from the MIPS reference, not from the decoder, so the tests do not just agree with the code they check. |

### Statistic definitions

* **Branch outcome** applies to conditional branches, `j`, `jal`, `jr` and `jalr`, judged by the PC of the next trace line.
* **The last instruction** in a trace has no next PC, so it is left out of the branch statistics.
* **No delay slots:** the trace is assumed to go straight from a branch to its destination or to `PC+4`.
* **Loads** are `lb lh lw lbu lhu`. **Stores** are `sb sh sw`.
* **Arithmetic** is `add` through `nor`, `slt`, `sltu`, and `addi addiu slti sltiu andi ori xori`. Shifts, `lui` and `mult`/`div` are not counted.
* **Register counts** include writes to `$0`. Unknown opcodes (for example coprocessor instructions) touch no registers.

## 🧪 Tests

```bash
tests/run_tests.sh
```

Each folder in `tests/cases/` holds a `trace.txt` and the expected `statistics.txt`. The `--decode` mode has its own checks (a golden output, several words with `--pc`, and the error cases). One case checks the assembly text `--explain` prints for about 25 instruction forms, and the sample trace has a full golden copy of the explain output. The cases cover the original sample, a loop with a backward branch, `jr`/shift/`lui`, calls (`jal`, `jalr`, `bgezal`, `bltzal`), `mult`/`div` and HI/LO moves, unaligned memory operations, and conditional branches with an unknown coprocessor opcode. GitHub Actions runs them on Ubuntu and macOS for every push.

## 📂 Project structure

```
mips-instruction-decoder/
├── decoder.c             # decode(), explain mode and the statistics loop
├── trace.txt             # sample input trace
├── manual_proof.txt      # field-by-field hand decode of three instructions
├── CMakeLists.txt        # optional CMake build with ctest
├── tests/
│   ├── run_tests.sh      # builds the decoder and diffs every case and --decode check
│   ├── cli/              # golden outputs for --decode
│   ├── gen_cases.py      # generates cases from per-instruction annotations
│   └── cases/            # trace.txt + expected.txt per case
└── .github/workflows/    # CI
```

## 🛠 Tech stack

C99 with only `stdio.h` and `stdint.h`. The build uses `gcc`, `clang` or CMake, and the tests use a POSIX shell and Python 3.

## 👤 Author

Built by [Henrique Oliveira](https://github.com/henriquerovina), as a way to learn how computer architecture works by building it.

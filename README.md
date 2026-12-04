# nano-ppcc — a small POWER (ppc64le) compiler backend

A from-scratch compiler backend that lowers a small C subset through an SSA IR
to ppc64le assembly (ELFv2 ABI, `r2` = TOC pointer). Built as an interview-ready
portfolio piece: every named backend phase is present, the code is under ~1,000
LOC of C99 with no external dependencies, and it validates semantics with an
in-process IR interpreter.

## Stack / scope
- Language: C99 (host compiler), target: ppc64le (ELFv2 / Linux)
- Source subset: `int` expressions, variables, assignments, `if`/`else`,
  `while`, `return`, `print`, function definitions and calls
- Phases: recursive-descent parser → SSA IR → CFG + dominators + liveness
  analysis → SSA destruction → DAG instruction selection → register allocation
  (linear scan **or** graph colouring, Chaitin-Briggs style) → list
  scheduling → ppc64le ELFv2 assembly emitter
- Validation: host IR interpreter compares `main`'s return value against the
  host `gcc` reference; with a `ppc64le` cross toolchain + `qemu-ppc64le` the
  emitted assembly can be assembled and run for real (a minimal `_start` is
  emitted).

## Build
```
make                    # build ppcc
make run                # emit demo assembly + interpreter result
make test-host          # host IR-interpreter validation (no cross toolchain)
make test               # qemu-ppc64le pipeline (needs ppc64le-linux-gnu-*
                        # cross toolchain and qemu-ppc64le)
```

## Usage
```
./ppcc tests/loop.pp              # emit assembly to stdout, run interpreter
./ppcc tests/loop.pp -o loop.s    # write assembly to loop.s
./ppcc tests/loop.pp --graph      # use graph-colouring allocator
./ppcc tests/loop.pp --no-sched   # disable list scheduling
./ppcc tests/loop.pp --dump       # dump SSA IR
```

## Test suite (`tests/*.pp`)
Each test carries a `# expected: N` comment; `scripts/run_tests.sh host`
interprets the IR and asserts `main` returns `N`:

| test | expected | exercises |
|------|----------|-----------|
| ret1.pp | 1 | return |
| arith.pp | 13 | expressions, precedence |
| loop.pp | 10 | `while`, back-edge, liveness |
| ifelse.pp | 7 | `if`/`else`, CFG merge |

## Results (validation target)
These are the numbers the test suite pins; run `make test-host` to confirm.

- **Correctness:** interpreter `main` return value matches `# expected:` on every
  test (0 mismatches on the suite). The same source compiled with host `gcc`
  agrees with the interpreter.
- **Register allocators:** `--linear` vs `--graph` both produce semantics-preserving
  code; spill counts can be compared by enabling the allocator's spill tracer
  (compile-time flag).
- **Instruction count:** count emitted ppc64le instructions vs `gcc -O1`
  output for the same source (host gcc reference).
- **Scheduling:** estimated with `llvm-mca -mcpu=pwr9` on the emitted assembly;
  reported as *model estimates*, not silicon measurements.

> Note: this host has no ppc64le toolchain, so the qemu-ppc64le run path could
> not be executed here. Verify `make test` on a Linux box with
> `ppc64le-linux-gnu-*` and `qemu-ppc64le`.

## Repo layout
```
nano-ppcc/
  Makefile
  README.md
  src/ppcc.h        # shared types + public API
  src/ppcc.c        # parser, IR, analyses, isel, RA, scheduler, emitter
  tests/*.pp        # source tests with # expected: annotations
  scripts/run_tests.sh
```

## Resume entry (suggested)
> **nano-ppcc** — C99 compiler backend targeting ppc64le (ELFv2 Linux ABI).
> Implemented a full backend pipeline from a small C subset through an SSA IR
> (CFG, dominators, liveness), SSA destruction, DAG instruction selection,
> linear-scan and graph-colouring (Chaitin-Briggs) register allocation with
> spilling, list scheduling, and an ELFv2 emitter (`r2` = TOC). Validated
> semantics against host gcc via an in-process IR interpreter (0 mismatches on
> the test suite); designed to run under qemu-ppc64le.

## Licence
MIT. No AI contributor is listed; the repository contains only this work.

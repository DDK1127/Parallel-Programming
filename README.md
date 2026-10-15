# Parallel Programming

Assignments for the Parallel Programming course at NYCU, Fall 2025.

| HW | Topic | Report |
|:--:|:------|:------:|
| [HW0](HW0) | Monte Carlo estimation of π | — |
| [HW1](HW1) | SIMD programming and compiler auto-vectorization | [HackMD](https://hackmd.io/@DDK/H1yngpziGx) |

## HW0 — Monte Carlo π

Estimates π by throwing 10⁸ random points into the square [-1, 1]² and counting the ones that land inside the unit circle.

```bash
cd HW0
make
./pi.out
```

## HW1 — SIMD Programming

### Part 1: Vectorizing with PP intrinsics

Uses the course's simulated vector instruction set (`PPintrin.h`) to vectorize serial loops in `vectorOP.cpp`:

- **`clampedExpVector`**: computes `x^y` clamped to `9.999999`. Masks handle lanes that finish early and a tail where `N` is not a multiple of `VECTOR_WIDTH`.
- **`arraySumVector`**: accumulates per-lane partial sums, then reduces them in `log2(VECTOR_WIDTH)` steps with `hadd` + `interleave`.

```bash
cd HW1/part1
make VECTOR_WIDTH=4
./myexp -s 10000      # -s <N>: workload size, -l: print vector unit log
```

### Part 2: Clang auto-vectorization

Studies how Clang vectorizes simple loops by comparing the generated assembly (`assembly/`) under different conditions:

| File | Experiment |
|:-----|:-----------|
| `test1.c` | Element-wise add: effect of `restrict`, alignment hints and AVX2 |
| `test2.c` | `max()` loop rewritten so that it vectorizes (`test2.c.patch`) |
| `test3.c` | Reduction over doubles: why it needs `-ffast-math` to vectorize |

```bash
cd HW1/part2
make clean && make VECTORIZE=1 RESTRICT=1 ALIGN=1 AVX2=1
./test_auto_vectorize -t 1

# generate assembly instead, e.g. assembly/test1.vec.restr.align.avx2.s
make clean && make ASSEMBLE=1 VECTORIZE=1 RESTRICT=1 ALIGN=1 AVX2=1
```

Build flags (set to `1` to enable): `VECTORIZE`, `AVX2`, `FASTMATH` and `ASSEMBLE` change the compiler options. `RESTRICT` and `ALIGN` only add a suffix to the assembly file name; `__restrict` and `__builtin_assume_aligned` are edited in the source.

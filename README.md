# Parallel Programming

Assignments for the Parallel Programming course at NYCU, Fall 2026.

| HW | Topic | Report |
|:--:|:------|:------:|
| [HW0](HW0) | Monte Carlo estimation of π | — |
| [HW1](HW1) | SIMD programming and compiler auto-vectorization | [HackMD](https://hackmd.io/@DDK/H1yngpziGx) |
| [HW2](HW2) | Multi-thread programming (Pthreads, `std::thread`) | [HackMD](https://hackmd.io/@DDK/HJa-RlnoMe) |
| [HW3](HW3) | OpenMP programming (CG, PageRank, BFS) | — |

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

## HW2 — Multi-thread Programming

### Part 1: Monte Carlo π with Pthreads

`pi.c` splits the tosses across Pthreads. Each thread has its own xorshift32 state (no `rand()`, no locks) and uses AVX2 to test 8 points at a time. Hits are counted in a local variable and summed after `pthread_join`.

`pi_scalar.c` is the first version: Pthreads with a scalar xorshift64 generator.

```bash
cd HW2/part1
make
./pi.out 4 100000000      # <threads> <tosses>
```

### Part 2: Mandelbrot with `std::thread`

Only `mandelbrot_thread.cpp` is written by me; the rest is the course framework.

| File | Decomposition |
|:-----|:--------------|
| `mandelbrot_thread_block.cpp` | Contiguous blocks of rows (load imbalance, used for Q1/Q2) |
| `mandelbrot_thread_cyclic.cpp` | Rows dealt round-robin to threads |
| `mandelbrot_thread.cpp` | Cyclic rows + AVX2, 8 pixels per iteration (submitted version) |

```bash
cd HW2/part2
make
./mandelbrot -t 4          # -t <threads>, -v 2 for the second view
```

To try another version, copy it over `mandelbrot_thread.cpp` and run `make` again. The block version always prints the time of each thread; for the other two, add `-DPRINT_THREAD_TIME` to `CXXFLAGS`. `block.log` holds the per-thread timings of the block version.

## HW3 — OpenMP Programming

Only `cg_impl.c`, `page_rank.cpp` and `bfs.cpp` are written by me; the rest is the course framework. No report is required for this HW.

### Part 1: Conjugate Gradient

`cg_impl.c` parallelizes the loops in `conj_grad()` and `iterate()` with `omp parallel for` and `reduction`. Loops that read the same arrays are fused, e.g. `q = A.p` and `d = p.q` are done in one pass.

```bash
cd HW3/part1
make
./cg_grader
```

### Part 2: PageRank and BFS

- **`page_rank.cpp`**: pull-based PageRank. Each vertex sums `score / outdegree` of its incoming neighbors, so no atomics are needed. The mass of vertices with no outgoing edges is summed once per iteration.
- **`bfs.cpp`**:
  - **Top-down**: `__sync_bool_compare_and_swap` claims each vertex. Each thread collects new vertices in a local buffer and copies them to the frontier with one atomic add.
  - **Bottom-up**: the frontier is a bitmap (1 bit per vertex) so it stays in cache. Unvisited vertices stop at the first incoming neighbor on the frontier.
  - **Hybrid**: switches between the two with the rules from Beamer et al. (`doc/bfs.pdf`, α = 14, β = 24).

```bash
cd HW3/part2/page_rank
make
./pr_grader <graph_dir>

cd ../breadth_first_search
make
./bfs_grader <graph_dir>
```

The test graphs are only on the course workstation (`/data/pp/hw3/test`).

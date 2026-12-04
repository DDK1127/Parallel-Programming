# Parallel Programming

Assignments for the Parallel Programming course at NYCU, Fall 2026.

| HW | Topic | Report |
|:--:|:------|:------:|
| [HW0](HW0) | Monte Carlo estimation of π | — |
| [HW1](HW1) | SIMD programming and compiler auto-vectorization | [HackMD](https://hackmd.io/@DDK/H1yngpziGx) |
| [HW2](HW2) | Multi-thread programming (Pthreads, `std::thread`) | [HackMD](https://hackmd.io/@DDK/HJa-RlnoMe) |
| [HW3](HW3) | OpenMP programming (CG, PageRank, BFS) | — |
| [HW4](HW4) | MPI programming (π reductions, matrix multiplication) | — |
| [HW5](HW5) | CUDA programming (Mandelbrot) | — |
| [HW6](HW6) | OpenCL programming (image convolution) | — |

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

## HW4 — MPI Programming

Only the files in `part1/` and `part2/matmul.cc` are written by me; the rest is the course framework. No report is required for this HW.

### Part 1: Monte Carlo π with MPI

Each rank tosses `tosses / size` darts with its own xorshift64 generator (rank 0 also takes the remainder). The hit counts are combined on rank 0 in six ways:

| File | How the counts reach rank 0 |
|:-----|:----------------------------|
| `pi_block_linear.c` | `MPI_Send` / `MPI_Recv`, one worker at a time |
| `pi_block_tree.c` | Binary tree reduction with `MPI_Send` / `MPI_Recv` |
| `pi_nonblock_linear.c` | All `MPI_Irecv` posted first, then `MPI_Waitall` |
| `pi_gather.c` | `MPI_Gather` |
| `pi_reduce.c` | `MPI_Reduce` with `MPI_SUM` |
| `pi_one_side.c` | Workers `MPI_Put` into a window on rank 0 |

```bash
cd HW4/part1
mpicc pi_reduce.c -o pi_reduce
run --mpi=pmix -N 4 -n 4 -- ./pi_reduce 1000000000
```

### Part 2: Matrix multiplication

- **Setup (`construct_matrices`)**: A and B are stored as int16, since every value is in [0, 100]. Rank 0 scatters the rows of A and broadcasts B, then a barrier makes sure every rank has its data before the timed part starts.
- **Row split**: ranks on rank 0's node send their results without the network, so they get more rows. The ratio comes from a small cost model (compute time per row vs. link time per row) and a factor per number of remote ranks, measured on the workstation.
- **Kernel**: B is stored transposed, so each output is a dot product of two contiguous int16 rows. The loop computes 4 × 2 outputs at a time over blocks of 32 columns.
- **Sending C back**: workers send their rows in pieces under 48 KB. Each piece holds its minimum and a bit width, then the values packed as offsets (about 21 bits instead of 32). Rank 0 polls MPI while it computes its own rows and unpacks pieces as they arrive.

```bash
cd HW4/part2
make
run --mpi=pmix -N 4 -n 4 -- ./matmul /data/pp/hw4/test/data1_1
```

The test data is only on the course workstation (`/data/pp/hw4/test`).

`bench_kernel.cc` times kernel variants on one core (`g++-12 -O3 bench_kernel.cc && run -c 1 -- ./a.out`). The `*_log.txt` files and `final2_check.txt` hold the raw output of the tuning and correctness runs.

## HW5 — CUDA Programming

Only `kernel1.cu` to `kernel4.cu` are written by me; the rest is the course framework (`kernel.cu` is the empty template). No report is required for this HW.

Each kernel computes the Mandelbrot image on the GPU. The iteration loop is copied exactly from `mandel()` in `mandelbrot_serial.cpp`, so the output matches the GPU reference pixel by pixel.

| File | Work per thread | Memory |
|:-----|:----------------|:-------|
| `kernel1.cu` | 1 pixel | `new` on the host, `cudaMalloc` on the GPU |
| `kernel2.cu` | 1 pixel | `cudaHostAlloc` + `cudaMallocPitch`. Only a 128-row pinned staging buffer is allocated, because pinning the whole image costs more than the kernel |
| `kernel3.cu` | 4 pixels in a row | Same as `kernel2.cu` |
| `kernel4.cu` | 1 pixel | `cudaMalloc`, copied straight into the output. Brent's cycle check stops a pixel early once `z` repeats exactly, which means it never escapes |

```bash
cd HW5
make KERNEL=kernel4
run -- ./mandelbrot -g 1 -i 100000 --view 2   # -g 1 skips the slow CPU serial run
```

## HW6 — OpenCL Programming

Only `host_fe.c` and `kernel.cl` are written by me; the rest is the course framework. No report is required for this HW.

`convolution()` applies a filter to a grayscale image with zero padding, one work-item per output pixel. Most of the time goes to setup and data transfer, not to the convolution, so the host side does most of the work:

- **Less data over PCIe**: the input is sent as one byte per pixel, since `read_image()` only produces integers in [0, 255]. When every weight is an integer and the result fits in a `short`, the output comes back as 2 bytes per pixel; any other filter falls back to `float`.
- **Only non-zero weights**: the host lists the non-zero filter entries as (dx, dy, weight), so the kernel skips zeros (filter1 has 6 of 49).
- **One buffer**: input, weights and output share one device buffer.
- **Reuse across calls**: the command queue, kernel and buffers are created once and kept in `static` variables; they are recreated if the context or program changes, and grown if an image needs more room. The host staging area is pinned memory, mapped once, so copies go straight over DMA.

```bash
cd HW6
make
run -- ./conv -f 2      # -f 1, 2 or 3 picks filter1.csv to filter3.csv
```

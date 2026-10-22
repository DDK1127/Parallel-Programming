#include <array>
#include <cstdio>
#include <cstdlib>
#include <immintrin.h>
#include <thread>

#include "cycle_timer.h"

struct WorkerArgs
{
    float x0, x1;
    float y0, y1;
    unsigned int width;
    unsigned int height;
    int maxIterations;
    int *output;
    int threadId;
    int numThreads;
};

extern void mandelbrot_serial(float x0,
                              float y0,
                              float x1,
                              float y1,
                              int width,
                              int height,
                              int start_row,
                              int num_rows,
                              int max_iterations,
                              int *output);

namespace
{

// Same as mandel() in mandelbrot_serial.cpp, used for leftover pixels
int mandel_scalar(float c_re, float c_im, int count)
{
    float z_re = c_re, z_im = c_im;
    int i;
    for (i = 0; i < count; ++i)
    {
        if (z_re * z_re + z_im * z_im > 4.f)
            break;

        float new_re = (z_re * z_re) - (z_im * z_im);
        float new_im = 2.f * z_re * z_im;
        z_re = c_re + new_re;
        z_im = c_im + new_im;
    }
    return i;
}

// Compute one row, 8 pixels at a time with AVX2.
// Uses the same float operations in the same order as mandel(),
// so the results match the serial version exactly.
__attribute__((target("avx2"))) void mandel_row_avx2(
    float x0, float y0, float dx, float dy, int width, int row, int max_iterations, int *output)
{
    const __m256 four = _mm256_set1_ps(4.f);
    const __m256 two = _mm256_set1_ps(2.f);
    const __m256 vx0 = _mm256_set1_ps(x0);
    const __m256 vdx = _mm256_set1_ps(dx);
    const __m256 c_im = _mm256_set1_ps(y0 + ((float)row * dy));
    const __m256i lane = _mm256_setr_epi32(0, 1, 2, 3, 4, 5, 6, 7);

    int *out = output + row * width;
    int i = 0;
    for (; i + 8 <= width; i += 8)
    {
        // x = x0 + i * dx for 8 pixels
        __m256i idx = _mm256_add_epi32(_mm256_set1_epi32(i), lane);
        __m256 c_re = _mm256_add_ps(vx0, _mm256_mul_ps(_mm256_cvtepi32_ps(idx), vdx));

        __m256 z_re = c_re, z_im = c_im;
        __m256 alive = _mm256_castsi256_ps(_mm256_set1_epi32(-1));
        __m256i iters = _mm256_setzero_si256();

        for (int k = 0; k < max_iterations; ++k)
        {
            __m256 re2 = _mm256_mul_ps(z_re, z_re);
            __m256 im2 = _mm256_mul_ps(z_im, z_im);
            __m256 mag = _mm256_add_ps(re2, im2);

            // A lane stays alive until |z|^2 > 4 for the first time
            alive = _mm256_and_ps(alive, _mm256_cmp_ps(mag, four, _CMP_NGT_UQ));
            if (_mm256_movemask_ps(alive) == 0)
                break;
            // Alive lanes are -1, so subtracting adds 1
            iters = _mm256_sub_epi32(iters, _mm256_castps_si256(alive));

            __m256 new_re = _mm256_sub_ps(re2, im2);
            __m256 new_im = _mm256_mul_ps(_mm256_mul_ps(two, z_re), z_im);
            z_re = _mm256_add_ps(c_re, new_re);
            z_im = _mm256_add_ps(c_im, new_im);
        }

        _mm256_storeu_si256((__m256i *)(out + i), iters);
    }

    // Leftover pixels when width is not a multiple of 8
    for (; i < width; ++i)
    {
        float x = x0 + ((float)i * dx);
        float y = y0 + ((float)row * dy);
        out[i] = mandel_scalar(x, y, max_iterations);
    }
}

} // namespace

//
// worker_thread_start --
//
// Thread entrypoint.
void worker_thread_start(WorkerArgs *const args)
{
#ifdef PRINT_THREAD_TIME
    double start_time = CycleTimer::current_seconds();
#endif

    float dx = (args->x1 - args->x0) / (float)args->width;
    float dy = (args->y1 - args->y0) / (float)args->height;

    // Cyclic decomposition: thread i takes rows i, i + N, i + 2N, ...
    for (int row = args->threadId; row < (int)args->height; row += args->numThreads)
    {
        mandel_row_avx2(args->x0, args->y0, dx, dy, args->width, row, args->maxIterations,
                        args->output);
    }

#ifdef PRINT_THREAD_TIME
    double end_time = CycleTimer::current_seconds();
    printf("[thread %d]:\t\t[%.3f] ms\n", args->threadId, (end_time - start_time) * 1000);
#endif
}

//
// mandelbrot_thread --
//
// Multi-threaded implementation of mandelbrot set image generation.
// Threads of execution are created by spawning std::threads.
void mandelbrot_thread(int num_threads,
                       float x0,
                       float y0,
                       float x1,
                       float y1,
                       int width,
                       int height,
                       int max_iterations,
                       int *output)
{
    static constexpr int max_threads = 32;

    if (num_threads > max_threads)
    {
        fprintf(stderr, "Error: Max allowed threads is %d\n", max_threads);
        exit(1);
    }

    // Creates thread objects that do not yet represent a thread.
    std::array<std::thread, max_threads> workers;
    std::array<WorkerArgs, max_threads> args = {};

    for (int i = 0; i < num_threads; i++)
    {
        // TODO FOR PP STUDENTS: You may or may not wish to modify
        // the per-thread arguments here.  The code below copies the
        // same arguments for each thread
        args[i].x0 = x0;
        args[i].y0 = y0;
        args[i].x1 = x1;
        args[i].y1 = y1;
        args[i].width = width;
        args[i].height = height;
        args[i].maxIterations = max_iterations;
        args[i].numThreads = num_threads;
        args[i].output = output;

        args[i].threadId = i;
    }

    // Spawn the worker threads.  Note that only numThreads-1 std::threads
    // are created and the main application thread is used as a worker
    // as well.
    for (int i = 1; i < num_threads; i++)
    {
        workers[i] = std::thread(worker_thread_start, &args[i]);
    }

    worker_thread_start(&args[0]);

    // join worker threads
    for (int i = 1; i < num_threads; i++)
    {
        workers[i].join();
    }
}

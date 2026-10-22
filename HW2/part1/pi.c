#include <immintrin.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct
{
    long long tosses;
    uint32_t seed;
    long long hits;
} Task;

// One xorshift32 step on 8 lanes
static inline __m256i xorshift32_avx(__m256i *s)
{
    __m256i x = *s;
    x = _mm256_xor_si256(x, _mm256_slli_epi32(x, 13));
    x = _mm256_xor_si256(x, _mm256_srli_epi32(x, 17));
    x = _mm256_xor_si256(x, _mm256_slli_epi32(x, 5));
    return *s = x;
}

static inline uint32_t xorshift32(uint32_t *s)
{
    uint32_t x = *s;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return *s = x;
}

static void *worker(void *arg)
{
    Task *task = (Task *)arg;
    uint32_t seed = task->seed;

    // 16 distinct non-zero seeds: 8 for x, 8 for y
    uint32_t init[16];
    for (int i = 0; i < 16; i++)
        init[i] = xorshift32(&seed) | 1u;
    __m256i sx = _mm256_loadu_si256((const __m256i *)&init[0]);
    __m256i sy = _mm256_loadu_si256((const __m256i *)&init[8]);

    const __m256 scale = _mm256_set1_ps(0x1p-24f);
    const __m256 one = _mm256_set1_ps(1.0f);
    __m256i count = _mm256_setzero_si256();

    long long vec_iters = task->tosses / 8;
    for (long long i = 0; i < vec_iters; i++)
    {
        // Top 24 bits -> float in [0, 1)
        __m256 x
            = _mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_srli_epi32(xorshift32_avx(&sx), 8)), scale);
        __m256 y
            = _mm256_mul_ps(_mm256_cvtepi32_ps(_mm256_srli_epi32(xorshift32_avx(&sy), 8)), scale);
        __m256 d = _mm256_fmadd_ps(x, x, _mm256_mul_ps(y, y));
        // Inside lanes are all ones (-1), so subtracting adds 1
        __m256 in = _mm256_cmp_ps(d, one, _CMP_LE_OQ);
        count = _mm256_sub_epi32(count, _mm256_castps_si256(in));
    }

    uint32_t lanes[8];
    _mm256_storeu_si256((__m256i *)lanes, count);
    long long hits = 0;
    for (int i = 0; i < 8; i++)
        hits += lanes[i];

    // Leftover tosses (fewer than 8)
    for (long long i = vec_iters * 8; i < task->tosses; i++)
    {
        float x = (float)(xorshift32(&seed) >> 8) * 0x1p-24f;
        float y = (float)(xorshift32(&seed) >> 8) * 0x1p-24f;
        if (x * x + y * y <= 1.0f)
            hits++;
    }

    task->hits = hits;
    return NULL;
}

int main(int argc, char *argv[])
{
    if (argc != 3)
    {
        fprintf(stderr, "Usage: %s <threads> <tosses>\n", argv[0]);
        return 1;
    }

    int threads = atoi(argv[1]);
    long long tosses = atoll(argv[2]);

    pthread_t *tid = malloc(sizeof(pthread_t) * threads);
    Task *tasks = malloc(sizeof(Task) * threads);

    // Split tosses evenly; the first rem threads get one extra
    long long base = tosses / threads, rem = tosses % threads;
    for (int t = 0; t < threads; t++)
    {
        tasks[t].tosses = base + (t < rem);
        tasks[t].seed = 0x9E3779B9u * (uint32_t)(t + 1);
        pthread_create(&tid[t], NULL, worker, &tasks[t]);
    }

    long long total = 0;
    for (int t = 0; t < threads; t++)
    {
        pthread_join(tid[t], NULL);
        total += tasks[t].hits;
    }

    printf("%lf\n", 4.0 * (double)total / (double)tosses);
    free(tid);
    free(tasks);
    return 0;
}
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

typedef struct
{
    long long tosses;
    uint64_t seed;
    long long hits;
} Task;

static inline uint64_t xorshift64(uint64_t *s)
{
    uint64_t x = *s;
    x ^= x << 13;
    x ^= x >> 7;
    x ^= x << 17;
    return *s = x;
}

static void *worker(void *arg)
{
    Task *task = (Task *)arg;
    uint64_t state = task->seed;
    long long hits = 0;

    for (long long i = 0; i < task->tosses; i++)
    {
        uint64_t r = xorshift64(&state);
        float x = (float)(r >> 40) * 0x1p-24f;
        float y = (float)((r >> 16) & 0xFFFFFF) * 0x1p-24f;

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
        fprintf(stderr, "Usage: %s <thread> <tosses>\n", argv[0]);
        return 1;
    }

    int threads = atoi(argv[1]);
    long long tosses = atoll(argv[2]);

    pthread_t *tid = malloc(sizeof(pthread_t) * threads);
    Task *tasks = malloc(sizeof(Task) * threads);

    long long base = tosses / threads, rem = tosses % threads;
    for (int t = 0; t < threads; t++)
    {
        tasks[t].tosses = base + (t < rem);
        tasks[t].seed = 0x9E3779B97F4A7C15ULL * (t + 1);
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

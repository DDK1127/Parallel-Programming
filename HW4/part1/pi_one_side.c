#include <mpi.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>

#define SEED 12345

// Count tosses that land in the quarter circle.
static long long int count_hits(long long int n, unsigned long long seed)
{
    // xorshift64, state must not be zero
    unsigned long long s = seed * 0x9E3779B97F4A7C15ULL + 1;
    long long int hits = 0;
    for (long long int i = 0; i < n; i++)
    {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        // 31-bit x and y, so x*x + y*y fits in 64 bits
        unsigned long long x = s >> 33;
        unsigned long long y = s & 0x7FFFFFFFULL;
        if (x * x + y * y <= (1ULL << 62))
        {
            hits++;
        }
    }
    return hits;
}

int main(int argc, char **argv)
{
    // --- DON'T TOUCH ---
    MPI_Init(&argc, &argv);
    double start_time = MPI_Wtime();
    double pi_result;
    long long int tosses = atoi(argv[1]);
    int world_rank, world_size;
    // ---

    MPI_Win win;

    // TODO: MPI init
    // TODO: MPI init
    MPI_Comm_rank(MPI_COMM_WORLD, &world_rank);
    MPI_Comm_size(MPI_COMM_WORLD, &world_size);

    // Rank 0 also takes the remainder.
    long long int my_tosses = tosses / world_size;
    if (world_rank == 0)
    {
        my_tosses += tosses % world_size;
    }
    long long int count = count_hits(my_tosses, (unsigned long long)world_rank * SEED);
    long long int *counts = NULL;

    if (world_rank == 0)
    {
        // Main
        // Expose one slot per rank in the window.
        MPI_Alloc_mem((MPI_Aint)(world_size * sizeof(long long int)), MPI_INFO_NULL,(void *)&counts);
        for (int i = 0; i < world_size; i++)
        {
            counts[i] = 0;
        }
        counts[0] = count;
        MPI_Win_create(counts, (MPI_Aint)(world_size * sizeof(long long int)), sizeof(long long int), MPI_INFO_NULL, MPI_COMM_WORLD, &win);
    }
    else
    {
        // Workers expose no memory.
        MPI_Win_create(NULL, 0, 1, MPI_INFO_NULL, MPI_COMM_WORLD, &win);

        // Write my count into slot world_rank on rank 0.
        MPI_Win_lock(MPI_LOCK_SHARED, 0, 0, win);
        MPI_Put(&count, 1, MPI_LONG_LONG, 0, world_rank, 1, MPI_LONG_LONG, win);
        MPI_Win_unlock(0, win);
    }

    MPI_Win_free(&win);

    if (world_rank == 0)
    {
        // TODO: handle PI result
        // MPI_Win_free waits for all ranks, so every put is done here.
        long long int total = 0;
        for (int i = 0; i < world_size; i++)
        {
            total += counts[i];
        }
        MPI_Free_mem(counts);
        pi_result = 4.0 * total / tosses;

        // --- DON'T TOUCH ---
        double end_time = MPI_Wtime();
        printf("%lf\n", pi_result);
        printf("MPI running time: %lf Seconds\n", end_time - start_time);
        // ---
    }

    MPI_Finalize();
    return 0;
}

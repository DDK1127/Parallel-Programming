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

    if (world_rank > 0)
    {
        // TODO: MPI workers
        MPI_Send(&count, 1, MPI_LONG_LONG, 0, 0, MPI_COMM_WORLD);
    }
    else if (world_rank == 0)
    {
        // TODO: non-blocking MPI communication.
        // Use MPI_Irecv, MPI_Wait or MPI_Waitall.

        int workers = world_size - 1;
        // MPI_Request requests[];
        MPI_Request *requests = malloc(workers * sizeof(MPI_Request));
        long long int *counts = malloc(workers * sizeof(long long int));

        // Post all receives first, then wait for them together.
        for (int i = 0; i < workers; i++)
        {
            MPI_Irecv(&counts[i], 1, MPI_LONG_LONG, i + 1, 0, MPI_COMM_WORLD, &requests[i]);
        }

        // MPI_Waitall();
        MPI_Waitall(workers, requests, MPI_STATUSES_IGNORE);

        for (int i = 0; i < workers; i++)
        {
            count += counts[i];
        }
        free(requests);
        free(counts);
    }

    if (world_rank == 0)
    {
        // TODO: PI result
        pi_result = 4.0 * count / tosses;

        // --- DON'T TOUCH ---
        double end_time = MPI_Wtime();
        printf("%lf\n", pi_result);
        printf("MPI running time: %lf Seconds\n", end_time - start_time);
        // ---
    }

    MPI_Finalize();
    return 0;
}

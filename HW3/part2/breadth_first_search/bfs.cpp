#include "bfs.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <omp.h>
#include <vector>

#include "../common/graph.h"

#ifdef VERBOSE
#include "../common/CycleTimer.h"
#include <stdio.h>
#endif // VERBOSE

constexpr int ROOT_NODE_ID = 0;
constexpr int NOT_VISITED_MARKER = -1;

void vertex_set_clear(VertexSet *list)
{
    list->count = 0;
}

void vertex_set_init(VertexSet *list, int count)
{
    list->max_vertices = count;
    list->vertices = new int[list->max_vertices];
    vertex_set_clear(list);
}

void vertex_set_destroy(VertexSet *list)
{
    delete[] list->vertices;
}

// Take one step of "top-down" BFS.  For each vertex on the frontier,
// follow all outgoing edges, and add all neighboring vertices to the
// new_frontier.
long long top_down_step(Graph g, VertexSet *frontier, VertexSet *new_frontier, int *distances,
                        int next_dist)
{
    long long new_edges = 0;

#pragma omp parallel reduction(+ : new_edges)
    {
        // Each thread collects new vertices locally, then copies them
        // into new_frontier once, so only one atomic add per thread.
        std::vector<int> local;

#pragma omp for schedule(dynamic, 64) nowait
        for (int i = 0; i < frontier->count; i++)
        {
            int node = frontier->vertices[i];
            const Vertex *end = outgoing_end(g, node);
            for (const Vertex *v = outgoing_begin(g, node); v != end; v++)
            {
                int outgoing = *v;
                // Plain read first: skip the CAS if already visited
                if (distances[outgoing] == NOT_VISITED_MARKER &&
                    __sync_bool_compare_and_swap(&distances[outgoing], NOT_VISITED_MARKER,
                                                 next_dist))
                {
                    local.push_back(outgoing);
                    new_edges += outgoing_size(g, outgoing);
                }
            }
        }

        int index = __sync_fetch_and_add(&new_frontier->count, (int)local.size());
        std::copy(local.begin(), local.end(), new_frontier->vertices + index);
    }

    return new_edges;
}

void init_distances(Graph graph, int *distances)
{
#pragma omp parallel for
    for (int i = 0; i < graph->num_nodes; i++)
        distances[i] = NOT_VISITED_MARKER;
    distances[ROOT_NODE_ID] = 0;
}

// Implements top-down BFS.
//
// Result of execution is that, for each node in the graph, the
// distance to the root is stored in sol.distances.
void bfs_top_down(Graph graph, solution *sol)
{

    VertexSet list1;
    VertexSet list2;
    vertex_set_init(&list1, graph->num_nodes);
    vertex_set_init(&list2, graph->num_nodes);

    VertexSet *frontier = &list1;
    VertexSet *new_frontier = &list2;

    init_distances(graph, sol->distances);

    // setup frontier with the root node
    frontier->vertices[frontier->count++] = ROOT_NODE_ID;

    int level = 0;
    while (frontier->count != 0)
    {

#ifdef VERBOSE
        double start_time = CycleTimer::current_seconds();
#endif

        vertex_set_clear(new_frontier);

        top_down_step(graph, frontier, new_frontier, sol->distances, level + 1);

#ifdef VERBOSE
        double end_time = CycleTimer::current_seconds();
        printf("frontier=%-10d %.4f sec\n", frontier->count, end_time - start_time);
#endif

        // swap pointers
        VertexSet *tmp = frontier;
        frontier = new_frontier;
        new_frontier = tmp;
        level++;
    }

    // free memory
    vertex_set_destroy(&list1);
    vertex_set_destroy(&list2);
}

// Frontier as a bitmap: bit v is 1 if vertex v is on the frontier.
// It is 32x smaller than distances[], so it stays in cache much better.
// BITMAP_CHUNK is a multiple of 64, so one 64-bit word is always
// written by only one thread (no atomics needed).
constexpr int BITMAP_CHUNK = 1024;

inline bool test_bit(const uint64_t *bits, int v)
{
    return (bits[v >> 6] >> (v & 63)) & 1;
}

inline int bitmap_words(Graph g)
{
    return (g->num_nodes + 63) / 64;
}

// Build the frontier bitmap from distances[] == level
void build_bitmap(Graph g, const int *distances, int level, uint64_t *bits)
{
    const int n = g->num_nodes;

#pragma omp parallel for schedule(static)
    for (int w = 0; w < bitmap_words(g); w++)
    {
        uint64_t word = 0;
        int end = std::min(n, (w + 1) * 64);
        for (int v = w * 64; v < end; v++)
        {
            if (distances[v] == level)
                word |= 1ULL << (v & 63);
        }
        bits[w] = word;
    }
}

// Take one step of "bottom-up" BFS.
// Each unvisited vertex looks at its incoming neighbors, and joins
// the next level if one of them is on the frontier.
// Returns the number of vertices added.
int bottom_up_step(Graph g, int *distances, int level, const uint64_t *frontier,
                   uint64_t *next)
{
    int count = 0;

#pragma omp parallel for schedule(static)
    for (int w = 0; w < bitmap_words(g); w++)
        next[w] = 0;

#pragma omp parallel for schedule(dynamic, BITMAP_CHUNK) reduction(+ : count)
    for (int v = 0; v < g->num_nodes; v++)
    {
        if (distances[v] != NOT_VISITED_MARKER)
            continue;

        const Vertex *end = incoming_end(g, v);
        for (const Vertex *u = incoming_begin(g, v); u != end; u++)
        {
            if (test_bit(frontier, *u))
            {
                // Only this iteration writes distances[v]: no CAS needed
                distances[v] = level + 1;
                next[v >> 6] |= 1ULL << (v & 63);
                count++;
                break;
            }
        }
    }

    return count;
}


void bfs_bottom_up(Graph graph, solution *sol)
{
    // For PP students:
    //
    // You will need to implement the "bottom up" BFS here as
    // described in the handout.
    //
    // As a result of your code's execution, sol.distances should be
    // correctly populated for all nodes in the graph.
    //
    // As was done in the top-down case, you may wish to organize your
    // code by creating subroutine bottom_up_step() that is called in
    // each step of the BFS process.
    uint64_t *frontier = new uint64_t[bitmap_words(graph)];
    uint64_t *next = new uint64_t[bitmap_words(graph)];

    init_distances(graph, sol->distances);
    build_bitmap(graph, sol->distances, 0, frontier);

    int level = 0;
    while (bottom_up_step(graph, sol->distances, level, frontier, next) != 0)
    {
        std::swap(frontier, next);
        level++;
    }

    delete[] frontier;
    delete[] next;
}

// Put every vertex with distances[] == level into frontier.
// Used when hybrid BFS switches from bottom-up back to top-down.
void build_frontier(Graph g, const int *distances, int level, VertexSet *frontier)
{
    vertex_set_clear(frontier);

#pragma omp parallel
    {
        std::vector<int> local;

#pragma omp for schedule(static) nowait
        for (int v = 0; v < g->num_nodes; v++)
        {
            if (distances[v] == level)
                local.push_back(v);
        }

        int index = __sync_fetch_and_add(&frontier->count, (int)local.size());
        std::copy(local.begin(), local.end(), frontier->vertices + index);
    }
}


void bfs_hybrid(Graph graph, solution *sol)
{
    // For PP students:
    //
    // You will need to implement the "hybrid" BFS here as
    // described in the handout.
    // Switch rules from the paper (Beamer et al.):
    //   top-down -> bottom-up when frontier edges > unexplored edges / ALPHA
    //   bottom-up -> top-down when frontier size < num_nodes / BETA


    // Switch rules from the paper (Beamer et al.):
    //   top-down -> bottom-up when frontier edges > unexplored edges / ALPHA
    //   bottom-up -> top-down when frontier size < num_nodes / BETA
    constexpr long long ALPHA = 14;
    constexpr int BETA = 24;

    VertexSet list1;
    VertexSet list2;
    vertex_set_init(&list1, graph->num_nodes);
    vertex_set_init(&list2, graph->num_nodes);

    VertexSet *frontier = &list1;
    VertexSet *new_frontier = &list2;

    uint64_t *bits = new uint64_t[bitmap_words(graph)];
    uint64_t *next_bits = new uint64_t[bitmap_words(graph)];

    init_distances(graph, sol->distances);
    frontier->vertices[frontier->count++] = ROOT_NODE_ID;

    // Edges going out of the frontier, and out of unvisited vertices
    long long frontier_edges = outgoing_size(graph, ROOT_NODE_ID);
    long long unexplored_edges = graph->num_edges - frontier_edges;
    int frontier_size = 1;
    bool bottom_up = false;

    int level = 0;
    while (frontier_size != 0)
    {
        if (!bottom_up && frontier_edges > unexplored_edges / ALPHA)
        {
            // Bottom-up needs the frontier as a bitmap
            build_bitmap(graph, sol->distances, level, bits);
            bottom_up = true;
        }
        else if (bottom_up && frontier_size < graph->num_nodes / BETA)
        {
            // Top-down needs the frontier as a list again
            build_frontier(graph, sol->distances, level, frontier);
            bottom_up = false;
        }

        if (bottom_up)
        {
            frontier_size = bottom_up_step(graph, sol->distances, level, bits, next_bits);
            std::swap(bits, next_bits);
        }
        else
        {
            vertex_set_clear(new_frontier);
            frontier_edges =
                top_down_step(graph, frontier, new_frontier, sol->distances, level + 1);
            unexplored_edges -= frontier_edges;
            frontier_size = new_frontier->count;

            VertexSet *tmp = frontier;
            frontier = new_frontier;
            new_frontier = tmp;
        }
        level++;
    }

    vertex_set_destroy(&list1);
    vertex_set_destroy(&list2);
    delete[] bits;
    delete[] next_bits;
}

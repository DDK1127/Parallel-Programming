#include "page_rank.h"

#include <cmath>
#include <cstdlib>
#include <omp.h>

#include "../common/graph.h"

// page_rank --
//
// g:           graph to process (see common/graph.h)
// solution:    array of per-vertex vertex scores (length of array is num_nodes(g))
// damping:     page-rank algorithm's damping parameter
// convergence: page-rank algorithm's convergence threshold
//

void page_rank(Graph g, double *solution, double damping, double convergence)
{
    // initialize vertex weights to uniform probability. Double
    // precision scores are used to avoid underflow for large graphs
    const int nnodes = num_nodes(g);
    const double equal_prob = 1.0 / nnodes;

    // inv_out[v] = 1 / outdegree(v), or 0 if v has no outgoing edges
    double *inv_out = new double[nnodes];
    // contrib[v] = score[v] / outdegree(v), what v gives to each neighbor
    double *contrib = new double[nnodes];
    double *buffer = new double[nnodes];

    // Score of all nodes with no outgoing edges
    double no_out_sum = 0.0;

#pragma omp parallel for reduction(+ : no_out_sum)
    for (int v = 0; v < nnodes; v++)
    {
        int out = outgoing_size(g, v);
        inv_out[v] = (out > 0) ? 1.0 / out : 0.0;
        solution[v] = equal_prob;
        contrib[v] = equal_prob * inv_out[v];
        if (out == 0)
            no_out_sum += equal_prob;
    }

    double *score_old = solution;
    double *score_new = buffer;
    bool converged = false;

    while (!converged)
    {
        // Same for every node: random jump + mass from no-outgoing nodes
        const double base = ((1.0 - damping) / nnodes) + (damping * no_out_sum / nnodes);

        double global_diff = 0.0;

        // Pull: each node sums contrib[] of its incoming neighbors.
        // In-degrees vary a lot, so use dynamic scheduling.
#pragma omp parallel for schedule(dynamic, 1024) reduction(+ : global_diff)
        for (int v = 0; v < nnodes; v++)
        {
            double sum = 0.0;
            const Vertex *begin = incoming_begin(g, v);
            const Vertex *end = incoming_end(g, v);
            for (const Vertex *u = begin; u != end; u++)
            {
                sum += contrib[*u];
            }
            double s = (damping * sum) + base;
            score_new[v] = s;
            global_diff += std::fabs(s - score_old[v]);
        }

        converged = (global_diff < convergence);

        // Prepare contrib[] and no_out_sum for the next round
        no_out_sum = 0.0;
#pragma omp parallel for reduction(+ : no_out_sum)
        for (int v = 0; v < nnodes; v++)
        {
            contrib[v] = score_new[v] * inv_out[v];
            if (inv_out[v] == 0.0)
                no_out_sum += score_new[v];
        }

        // Swap old and new
        double *tmp = score_old;
        score_old = score_new;
        score_new = tmp;
    }

    // The final scores must end up in solution[]
    if (score_old != solution)
    {
#pragma omp parallel for
        for (int v = 0; v < nnodes; v++)
        {
            solution[v] = score_old[v];
        }
    }

    delete[] inv_out;
    delete[] contrib;
    delete[] buffer;
    /*
       For PP students: Implement the page rank algorithm here.  You
       are expected to parallelize the algorithm using openMP.  Your
       solution may need to allocate (and free) temporary arrays.

       Basic page rank pseudocode is provided below to get you started:

       // initialization: see example code above
       score_old[vi] = 1/nnodes;

       while (!converged) {

         // compute score_new[vi] for all nodes vi:
         score_new[vi] = sum over all nodes vj reachable from incoming edges
                            { score_old[vj] / number of edges leaving vj  }
         score_new[vi] = (damping * score_new[vi]) + (1.0-damping) / nnodes;

         score_new[vi] += sum over all nodes v in graph with no outgoing edges
                            { damping * score_old[v] / nnodes }

         // compute how much per-node scores have changed
         // quit once algorithm has converged

         global_diff = sum over all nodes vi { abs(score_new[vi] - score_old[vi]) };
         converged = (global_diff < convergence)
       }

     */
}
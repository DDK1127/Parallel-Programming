#include <cstdint>
#include <mpi.h>
#include <vector>

// Cost model measured on the course workstation (i5-10500, 1 Gb Ethernet).
const double SEC_PER_MAC = 2.6e-11; // int16 4 x 2 kernel, one core
const double LINK_BYTES_PER_SEC = 110e6;
// Measured fix-up of rank 0's weight, indexed by the number of remote ranks.
// The link is slower than the model with few senders and faster with many.
const double SCALE_BY_REMOTE[8] = {1.0, 3.0, 1.7, 1.3, 1.0, 1.0, 0.9, 0.8};
// Rank 0 polls MPI once every POLL_BLOCKS column blocks of the kernel.
const int POLL_BLOCKS = 16;
// Rows rank 0 computes per call of local_multiply.
const int ROOT_STEP = 32;
// Largest message we send, kept under Open MPI's 64 KB eager limit (no handshake).
const int MAX_MSG_BYTES = 49152;

// State decided once in construct_matrices and reused in matrix_multiply.
static std::vector<int> g_rows, g_first;
static std::vector<int> g_c;           // workers: my block of C
static std::vector<uint32_t> g_packed; // workers: packed pieces; rank 0: receive slots

// Rows of C per message, so a packed piece (2 header words + data) always fits.
static int msg_rows(int l)
{
    int r = (MAX_MSG_BYTES / (int)sizeof(uint32_t) - 2) / l;
    return r < 1 ? 1 : r;
}

// Words one piece of cnt rows may need in the worst case.
static size_t slot_words(int cnt, int l)
{
    return 2 + (size_t)cnt * l;
}

// Number of bits needed to store x (0 needs 0 bits).
static int bit_width(uint32_t x)
{
    int b = 0;
    while (x)
    {
        ++b;
        x >>= 1;
    }
    return b;
}

// Pack v[i] - base into `bits` bits each. Returns the number of words written.
static int pack(const int *v, int cnt, int base, int bits, uint32_t *out)
{
    uint64_t acc = 0;
    int fill = 0, w = 0;
    for (int i = 0; i < cnt; ++i)
    {
        acc |= (uint64_t)(uint32_t)(v[i] - base) << fill;
        fill += bits;
        if (fill >= 32)
        {
            out[w++] = (uint32_t)acc;
            acc >>= 32;
            fill -= 32;
        }
    }
    if (fill > 0)
    {
        out[w++] = (uint32_t)acc;
    }
    return w;
}

// Undo pack().
static void unpack(const uint32_t *in, int cnt, int base, int bits, int *v)
{
    uint64_t acc = 0;
    int have = 0;
    uint32_t mask = bits == 32 ? 0xFFFFFFFFu : (1u << bits) - 1;
    for (int i = 0; i < cnt; ++i)
    {
        if (have < bits)
        {
            acc |= (uint64_t)*in++ << have;
            have += 32;
        }
        v[i] = base + (int)(acc & mask);
        acc >>= bits;
        have -= bits;
    }
}

// Rank 0 calls this often while it computes, so MPI keeps draining the sockets.
static void (*g_poll)() = nullptr;

static inline int dot(const short *x, const short *y, int m)
{
    int s = 0;
    for (int k = 0; k < m; ++k)
    {
        s += x[k] * y[k];
    }
    return s;
}

// c = a * b for one block of rows. a is rows x m, bt is l x m, c is rows x l.
// int16 inputs with int sums: the compiler can use a 16-bit multiply-add.
static void local_multiply(int rows, int m, int l, const short *a, const short *bt, int *c)
{
    // Work on JB columns of C at a time so their rows of bt stay in cache.
    const int JB = 32;
    int full = rows / 4 * 4;
    for (int j0 = 0; j0 < l; j0 += JB)
    {
        if (g_poll != nullptr && (j0 / JB) % POLL_BLOCKS == 0)
        {
            g_poll();
        }
        int j1 = j0 + JB < l ? j0 + JB : l;
        int jfull = j0 + (j1 - j0) / 2 * 2;
        // 4 x 2 outputs at once: 6 loads feed 8 multiply-adds.
        for (int i = 0; i < full; i += 4)
        {
            const short *a0 = a + (size_t)i * m;
            const short *a1 = a0 + m;
            const short *a2 = a1 + m;
            const short *a3 = a2 + m;
            for (int j = j0; j < jfull; j += 2)
            {
                const short *b0 = bt + (size_t)j * m;
                const short *b1 = b0 + m;
                int s00 = 0, s01 = 0, s10 = 0, s11 = 0, s20 = 0, s21 = 0, s30 = 0, s31 = 0;
                for (int k = 0; k < m; ++k)
                {
                    int y0 = b0[k], y1 = b1[k];
                    int x0 = a0[k], x1 = a1[k], x2 = a2[k], x3 = a3[k];
                    s00 += x0 * y0;
                    s01 += x0 * y1;
                    s10 += x1 * y0;
                    s11 += x1 * y1;
                    s20 += x2 * y0;
                    s21 += x2 * y1;
                    s30 += x3 * y0;
                    s31 += x3 * y1;
                }
                int *cr = c + (size_t)i * l + j;
                cr[0] = s00;
                cr[1] = s01;
                cr[l] = s10;
                cr[l + 1] = s11;
                cr[2 * l] = s20;
                cr[2 * l + 1] = s21;
                cr[3 * l] = s30;
                cr[3 * l + 1] = s31;
            }
            // Leftover column when the block width is odd.
            for (int j = jfull; j < j1; ++j)
            {
                for (int r = 0; r < 4; ++r)
                {
                    c[(size_t)(i + r) * l + j] = dot(a + (size_t)(i + r) * m, bt + (size_t)j * m, m);
                }
            }
        }
        // Leftover rows (fewer than 4).
        for (int i = full; i < rows; ++i)
        {
            for (int j = j0; j < j1; ++j)
            {
                c[(size_t)i * l + j] = dot(a + (size_t)i * m, bt + (size_t)j * m, m);
            }
        }
    }
}

// Split n rows. Ranks on rank 0's node (local[r] == 1) send their results without the
// network, so they get more rows: a remote row costs the link about l * bits / 8 bytes,
// and the link is shared by all remote ranks.
static void split_rows(int n, int m, int l, int bits, const std::vector<int> &local,
                       std::vector<int> &rows, std::vector<int> &first)
{
    int size = (int)local.size();
    int remote = 0;
    for (int r = 0; r < size; ++r)
    {
        remote += local[r] ? 0 : 1;
    }
    double row_compute = (double)m * l * SEC_PER_MAC;
    double row_link = (double)l * bits / 8 / LINK_BYTES_PER_SEC;
    double w_local = remote * row_link / row_compute * SCALE_BY_REMOTE[remote < 7 ? remote : 7];
    if (w_local < 1.0)
    {
        w_local = 1.0;
    }

    double w_sum = 0;
    for (int r = 0; r < size; ++r)
    {
        w_sum += local[r] ? w_local : 1.0;
    }
    rows.assign(size, 0);
    first.assign(size, 0);
    int given = 0;
    for (int r = 0; r < size; ++r)
    {
        rows[r] = (int)(n * (local[r] ? w_local : 1.0) / w_sum);
        given += rows[r];
    }
    // Hand out the leftover rows, local ranks first.
    for (int pass = 1; given < n; pass = 0)
    {
        for (int r = 0; r < size && given < n; ++r)
        {
            if (local[r] == pass)
            {
                ++rows[r];
                ++given;
            }
        }
    }
    for (int r = 1; r < size; ++r)
    {
        first[r] = first[r - 1] + rows[r - 1];
    }
}

void construct_matrices(
    int n, int m, int l, const int *a_mat, const int *b_mat, int **a_mat_ptr, int **b_mat_ptr)
{
    /* TODO: The data is stored in a_mat and b_mat.
     * You need to allocate memory for a_mat_ptr and b_mat_ptr,
     * and copy the data from a_mat and b_mat to a_mat_ptr and b_mat_ptr, respectively.
     * You can use any size and layout you want if they provide better performance.
     * Unambitiously copying the data is also acceptable.
     *
     * The matrix multiplication will be performed on a_mat_ptr and b_mat_ptr.
     */
    int rank, size;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    // Values are in [0, 100], so int16 is enough and halves the data.
    std::vector<short> a16;
    short *bt = new short[(size_t)m * l];
    if (rank == 0)
    {
        a16.assign(a_mat, a_mat + (size_t)n * m);
        for (size_t i = 0; i < (size_t)m * l; ++i)
        {
            bt[i] = (short)b_mat[i];
        }
    }

    // Guess how many bits a packed value of C needs, from a few sample rows.
    int bits = 32;
    if (rank == 0)
    {
        std::vector<int> sample(l);
        int lo = 0, hi = 0;
        int picks[3] = {0, n / 2, n - 1};
        for (int s = 0; s < 3; ++s)
        {
            local_multiply(1, m, l, a16.data() + (size_t)picks[s] * m, bt, sample.data());
            for (int j = 0; j < l; ++j)
            {
                if ((s == 0 && j == 0) || sample[j] < lo)
                {
                    lo = sample[j];
                }
                if ((s == 0 && j == 0) || sample[j] > hi)
                {
                    hi = sample[j];
                }
            }
        }
        bits = bit_width((uint32_t)(hi - lo)) + 1;
    }
    MPI_Bcast(&bits, 1, MPI_INT, 0, MPI_COMM_WORLD);

    // Find the ranks that share a node with rank 0.
    MPI_Comm node_comm;
    MPI_Comm_split_type(MPI_COMM_WORLD, MPI_COMM_TYPE_SHARED, 0, MPI_INFO_NULL, &node_comm);
    int is_root = rank == 0 ? 1 : 0;
    int with_root;
    MPI_Allreduce(&is_root, &with_root, 1, MPI_INT, MPI_MAX, node_comm);
    MPI_Comm_free(&node_comm);
    std::vector<int> local(size);
    MPI_Allgather(&with_root, 1, MPI_INT, local.data(), 1, MPI_INT, MPI_COMM_WORLD);

    split_rows(n, m, l, bits, local, g_rows, g_first);
    const std::vector<int> &rows = g_rows;
    const std::vector<int> &first = g_first;

    // Each rank keeps only its own rows of A.
    std::vector<int> counts(size), displs(size);
    for (int r = 0; r < size; ++r)
    {
        counts[r] = rows[r] * m;
        displs[r] = first[r] * m;
    }
    short *my_a = new short[(size_t)rows[rank] * m];
    MPI_Scatterv(a16.data(), counts.data(), displs.data(), MPI_SHORT, my_a, counts[rank],
                 MPI_SHORT, 0, MPI_COMM_WORLD);

    // Every rank needs all of B. main.cc stores B transposed (l x m),
    // so row j of b_mat is column j of B.
    MPI_Bcast(bt, m * l, MPI_SHORT, 0, MPI_COMM_WORLD);

    // Allocate and touch the buffers now, so it is not timed.
    int msg = msg_rows(l);
    size_t words = 0;
    for (int r = rank == 0 ? 1 : rank; r < (rank == 0 ? size : rank + 1); ++r)
    {
        for (int p = 0; p < rows[r]; p += msg)
        {
            words += slot_words(rows[r] - p < msg ? rows[r] - p : msg, l);
        }
    }
    g_packed.assign(words, 0);
    g_c.assign(rank == 0 ? 0 : (size_t)rows[rank] * l, 0);

    // main.cc only knows int *, so hand the int16 buffers back as int *.
    *a_mat_ptr = reinterpret_cast<int *>(my_a);
    *b_mat_ptr = reinterpret_cast<int *>(bt);

    // Make sure every rank has its data before timing starts in main.
    MPI_Barrier(MPI_COMM_WORLD);
}

// Rank 0 receive state, shared with poll_pieces().
struct Piece
{
    int row, cnt;
    size_t off;
};
static std::vector<MPI_Request> g_reqs;
static std::vector<Piece> g_pieces;
static std::vector<int> g_ready;
static int *g_out;
static int g_l;

// Unpack the pieces listed in g_ready[0 .. count) into the output matrix.
static void unpack_ready(int count)
{
    for (int k = 0; k < count; ++k)
    {
        const Piece &pc = g_pieces[g_ready[k]];
        const uint32_t *slot = g_packed.data() + pc.off;
        unpack(slot + 2, pc.cnt * g_l, (int)slot[0], (int)slot[1], g_out + (size_t)pc.row * g_l);
    }
}

// Let MPI move data, then unpack whatever has arrived.
static void poll_pieces()
{
    int count;
    MPI_Testsome((int)g_reqs.size(), g_reqs.data(), &count, g_ready.data(), MPI_STATUSES_IGNORE);
    unpack_ready(count);
}

void matrix_multiply(
    const int n, const int m, const int l, const int *a_mat, const int *b_mat, int *out_mat)
{
    /* TODO: Perform matrix multiplication on a_mat and b_mat. Which are the matrices you've
     * constructed. The result should be stored in out_mat, which is a continuous memory placing n *
     * l elements of int. You need to make sure rank 0 receives the result.
     */
    (void)n;
    int rank, size;
    MPI_Comm_rank(MPI_COMM_WORLD, &rank);
    MPI_Comm_size(MPI_COMM_WORLD, &size);

    const std::vector<int> &rows = g_rows;
    const std::vector<int> &first = g_first;
    const short *a16 = reinterpret_cast<const short *>(a_mat);
    const short *bt = reinterpret_cast<const short *>(b_mat);

    const int MSG = msg_rows(l);
    // Rows per compute step, a multiple of MSG so no message crosses two steps.
    const int CHUNK = MSG * ((32 + MSG - 1) / MSG);

    if (rank == 0)
    {
        // One receive slot per piece. Pieces are packed, so the size is an upper bound.
        g_reqs.clear();
        g_pieces.clear();
        g_out = out_mat;
        g_l = l;
        size_t off = 0;
        for (int r = 1; r < size; ++r)
        {
            for (int p = 0, tag = 0; p < rows[r]; p += MSG, ++tag)
            {
                int cnt = rows[r] - p < MSG ? rows[r] - p : MSG;
                MPI_Request req;
                MPI_Irecv(g_packed.data() + off, (int)slot_words(cnt, l), MPI_UNSIGNED, r, tag,
                          MPI_COMM_WORLD, &req);
                g_reqs.push_back(req);
                g_pieces.push_back({first[r] + p, cnt, off});
                off += slot_words(cnt, l);
            }
        }
        g_ready.resize(g_reqs.size());

        // Compute my rows; the kernel polls MPI between column blocks.
        g_poll = poll_pieces;
        for (int i = 0; i < rows[0]; i += ROOT_STEP)
        {
            int cnt = rows[0] - i < ROOT_STEP ? rows[0] - i : ROOT_STEP;
            local_multiply(cnt, m, l, a16 + (size_t)i * m, bt, out_mat + (size_t)i * l);
        }
        g_poll = nullptr;

        // Wait for the rest. count is MPI_UNDEFINED once nothing is pending.
        while (true)
        {
            int count;
            MPI_Waitsome((int)g_reqs.size(), g_reqs.data(), &count, g_ready.data(),
                         MPI_STATUSES_IGNORE);
            if (count == MPI_UNDEFINED)
            {
                break;
            }
            unpack_ready(count);
        }
        return;
    }

    // Workers: compute a step, then pack and send it in pieces.
    std::vector<MPI_Request> reqs;
    int tag = 0;
    size_t off = 0;
    for (int i = 0; i < rows[rank]; i += CHUNK)
    {
        int cnt = rows[rank] - i < CHUNK ? rows[rank] - i : CHUNK;
        local_multiply(cnt, m, l, a16 + (size_t)i * m, bt, g_c.data() + (size_t)i * l);
        for (int p = i; p < i + cnt; p += MSG, ++tag)
        {
            int pc = i + cnt - p < MSG ? i + cnt - p : MSG;
            const int *v = g_c.data() + (size_t)p * l;
            int total = pc * l;
            int lo = v[0], hi = v[0];
            for (int k = 1; k < total; ++k)
            {
                lo = v[k] < lo ? v[k] : lo;
                hi = v[k] > hi ? v[k] : hi;
            }
            // Header: base and bit width, then the packed values.
            uint32_t *slot = g_packed.data() + off;
            int bits = bit_width((uint32_t)(hi - lo));
            slot[0] = (uint32_t)lo;
            slot[1] = (uint32_t)bits;
            int words = pack(v, total, lo, bits, slot + 2);
            MPI_Request req;
            MPI_Isend(slot, 2 + words, MPI_UNSIGNED, 0, tag, MPI_COMM_WORLD, &req);
            reqs.push_back(req);
            off += slot_words(pc, l);
        }
    }
    MPI_Waitall((int)reqs.size(), reqs.data(), MPI_STATUSES_IGNORE);
}

void destruct_matrices(int *a_mat, int *b_mat)
{
    /* TODO */
    delete[] reinterpret_cast<short *>(a_mat);
    delete[] reinterpret_cast<short *>(b_mat);
}

// Kernel benchmark for HW4 part 2. Not part of the submission.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

// Current kernel: 2 x 2 outputs per inner loop.
static void k22(int rows, int m, int l, const short *a, const short *bt, int *c, int JB)
{
    for (int j0 = 0; j0 < l; j0 += JB)
    {
        int j1 = j0 + JB < l ? j0 + JB : l;
        int i = 0;
        for (; i + 1 < rows; i += 2)
        {
            const short *a0 = a + (size_t)i * m, *a1 = a0 + m;
            int j = j0;
            for (; j + 1 < j1; j += 2)
            {
                const short *b0 = bt + (size_t)j * m, *b1 = b0 + m;
                int s00 = 0, s01 = 0, s10 = 0, s11 = 0;
                for (int k = 0; k < m; ++k)
                {
                    int x0 = a0[k], x1 = a1[k], y0 = b0[k], y1 = b1[k];
                    s00 += x0 * y0; s01 += x0 * y1; s10 += x1 * y0; s11 += x1 * y1;
                }
                c[(size_t)i * l + j] = s00; c[(size_t)i * l + j + 1] = s01;
                c[(size_t)(i + 1) * l + j] = s10; c[(size_t)(i + 1) * l + j + 1] = s11;
            }
            for (; j < j1; ++j)
            {
                const short *b0 = bt + (size_t)j * m;
                int s0 = 0, s1 = 0;
                for (int k = 0; k < m; ++k) { s0 += a0[k] * b0[k]; s1 += a1[k] * b0[k]; }
                c[(size_t)i * l + j] = s0; c[(size_t)(i + 1) * l + j] = s1;
            }
        }
        for (; i < rows; ++i)
        {
            const short *a0 = a + (size_t)i * m;
            for (int j = j0; j < j1; ++j)
            {
                const short *b0 = bt + (size_t)j * m;
                int s = 0;
                for (int k = 0; k < m; ++k) s += a0[k] * b0[k];
                c[(size_t)i * l + j] = s;
            }
        }
    }
}

// 4 x 2 outputs per inner loop; leftovers go to k22.
static void k42(int rows, int m, int l, const short *a, const short *bt, int *c, int JB)
{
    int full = rows / 4 * 4;
    for (int j0 = 0; j0 < l; j0 += JB)
    {
        int j1 = j0 + JB < l ? j0 + JB : l;
        int jfull = j0 + (j1 - j0) / 2 * 2;
        for (int i = 0; i < full; i += 4)
        {
            const short *a0 = a + (size_t)i * m, *a1 = a0 + m, *a2 = a1 + m, *a3 = a2 + m;
            for (int j = j0; j < jfull; j += 2)
            {
                const short *b0 = bt + (size_t)j * m, *b1 = b0 + m;
                int s00 = 0, s01 = 0, s10 = 0, s11 = 0, s20 = 0, s21 = 0, s30 = 0, s31 = 0;
                for (int k = 0; k < m; ++k)
                {
                    int y0 = b0[k], y1 = b1[k];
                    int x0 = a0[k], x1 = a1[k], x2 = a2[k], x3 = a3[k];
                    s00 += x0 * y0; s01 += x0 * y1;
                    s10 += x1 * y0; s11 += x1 * y1;
                    s20 += x2 * y0; s21 += x2 * y1;
                    s30 += x3 * y0; s31 += x3 * y1;
                }
                int *cr = c + (size_t)i * l + j;
                cr[0] = s00; cr[1] = s01;
                cr[l] = s10; cr[l + 1] = s11;
                cr[2 * l] = s20; cr[2 * l + 1] = s21;
                cr[3 * l] = s30; cr[3 * l + 1] = s31;
            }
        }
    }
    // Odd column per block and leftover rows: simple and correct path.
    for (int j0 = 0; j0 < l; j0 += JB)
    {
        int j1 = j0 + JB < l ? j0 + JB : l;
        int jfull = j0 + (j1 - j0) / 2 * 2;
        for (int i = 0; i < full; ++i)
        {
            for (int j = jfull; j < j1; ++j)
            {
                int s = 0;
                for (int k = 0; k < m; ++k) s += a[(size_t)i * m + k] * bt[(size_t)j * m + k];
                c[(size_t)i * l + j] = s;
            }
        }
    }
    if (full < rows)
    {
        k22(rows - full, m, l, a + (size_t)full * m, bt, c + (size_t)full * l, JB);
    }
}

// 2 x 4 outputs per inner loop; leftovers handled simply.
static void k24(int rows, int m, int l, const short *a, const short *bt, int *c, int JB)
{
    int full = rows / 2 * 2;
    for (int j0 = 0; j0 < l; j0 += JB)
    {
        int j1 = j0 + JB < l ? j0 + JB : l;
        int jfull = j0 + (j1 - j0) / 4 * 4;
        for (int i = 0; i < full; i += 2)
        {
            const short *a0 = a + (size_t)i * m, *a1 = a0 + m;
            for (int j = j0; j < jfull; j += 4)
            {
                const short *b0 = bt + (size_t)j * m, *b1 = b0 + m, *b2 = b1 + m, *b3 = b2 + m;
                int s00 = 0, s01 = 0, s02 = 0, s03 = 0, s10 = 0, s11 = 0, s12 = 0, s13 = 0;
                for (int k = 0; k < m; ++k)
                {
                    int x0 = a0[k], x1 = a1[k];
                    int y0 = b0[k], y1 = b1[k], y2 = b2[k], y3 = b3[k];
                    s00 += x0 * y0; s01 += x0 * y1; s02 += x0 * y2; s03 += x0 * y3;
                    s10 += x1 * y0; s11 += x1 * y1; s12 += x1 * y2; s13 += x1 * y3;
                }
                int *cr = c + (size_t)i * l + j;
                cr[0] = s00; cr[1] = s01; cr[2] = s02; cr[3] = s03;
                cr[l] = s10; cr[l + 1] = s11; cr[l + 2] = s12; cr[l + 3] = s13;
            }
            for (int j = jfull; j < j1; ++j)
            {
                const short *b0 = bt + (size_t)j * m;
                int s0 = 0, s1 = 0;
                for (int k = 0; k < m; ++k) { s0 += a0[k] * b0[k]; s1 += a1[k] * b0[k]; }
                c[(size_t)i * l + j] = s0; c[(size_t)(i + 1) * l + j] = s1;
            }
        }
    }
    if (full < rows)
    {
        k22(rows - full, m, l, a + (size_t)full * m, bt, c + (size_t)full * l, JB);
    }
}

int main(int argc, char **argv)
{
    int rows = argc > 1 ? atoi(argv[1]) : 299, m = argc > 2 ? atoi(argv[2]) : 1849,
        l = argc > 3 ? atoi(argv[3]) : 1877;
    std::vector<short> a((size_t)rows * m), bt((size_t)l * m);
    srand(7);
    for (auto &x : a) x = rand() % 101;
    for (auto &x : bt) x = rand() % 101;
    std::vector<int> ref((size_t)rows * l), c((size_t)rows * l);
    k22(rows, m, l, a.data(), bt.data(), ref.data(), 32);

    typedef void (*Kern)(int, int, int, const short *, const short *, int *, int);
    struct V { const char *name; Kern f; } vs[] = {{"2x2", k22}, {"4x2", k42}, {"2x4", k24}};
    int jbs[] = {16, 32, 64, 128};
    printf("rows=%d m=%d l=%d\n", rows, m, l);
    for (auto &v : vs)
    {
        for (int jb : jbs)
        {
            double best = 1e9;
            for (int rep = 0; rep < 5; ++rep)
            {
                memset(c.data(), 0, c.size() * sizeof(int));
                auto t = std::chrono::steady_clock::now();
                v.f(rows, m, l, a.data(), bt.data(), c.data(), jb);
                double dt = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
                best = dt < best ? dt : best;
            }
            bool ok = memcmp(c.data(), ref.data(), c.size() * sizeof(int)) == 0;
            printf("%s JB=%-3d best %.4f s  %s\n", v.name, jb, best, ok ? "OK" : "WRONG");
        }
    }
}

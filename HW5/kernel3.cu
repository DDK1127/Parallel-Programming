#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cuda.h>

// Pixels per thread, all in the same row.
const int GROUP = 4;

// Same loop as mandel() in mandelbrot_serial.cpp, so the result matches exactly.
__device__ int mandel(float c_re, float c_im, int count)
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

__global__ void mandel_kernel(int *img,
                              size_t pitch,
                              float lower_x,
                              float lower_y,
                              float step_x,
                              float step_y,
                              int res_x,
                              int res_y,
                              int max_iterations)
{
    // To avoid error caused by the floating number, use the following pseudo code
    //
    // float x = lowerX + thisX * stepX;
    // float y = lowerY + thisY * stepY;
    int first_x = (blockIdx.x * blockDim.x + threadIdx.x) * GROUP;
    int this_y = blockIdx.y * blockDim.y + threadIdx.y;
    if (this_y >= res_y)
    {
        return;
    }
    float y = lower_y + this_y * step_y;
    // Rows are pitch bytes apart, not res_x ints.
    int *row = (int *)((char *)img + this_y * pitch);

    for (int k = 0; k < GROUP; ++k)
    {
        int this_x = first_x + k;
        if (this_x >= res_x)
        {
            return;
        }
        float x = lower_x + this_x * step_x;
        row[this_x] = mandel(x, y, max_iterations);
    }
}

// Host front-end function that allocates the memory and launches the GPU kernel
void host_fe(float upper_x,
             float upper_y,
             float lower_x,
             float lower_y,
             int *img,
             int res_x,
             int res_y,
             int max_iterations)
{
    float step_x = (upper_x - lower_x) / (float)res_x;
    float step_y = (upper_y - lower_y) / (float)res_y;

    size_t row_bytes = (size_t)res_x * sizeof(int);
    // Method 3: pinned host memory, pitched GPU memory.
    // Pinning is slow and grows with size, so pin only a small staging buffer.
    const int CHUNK_ROWS = 128;
    int *host_buf;
    cudaHostAlloc((void **)&host_buf, row_bytes * CHUNK_ROWS, cudaHostAllocDefault);
    int *dev_img;
    size_t pitch;
    cudaMallocPitch((void **)&dev_img, &pitch, row_bytes, res_y);

    // Each thread covers GROUP pixels in a row, so the grid is GROUP times narrower.
    dim3 block(16, 16);
    int cols = (res_x + GROUP - 1) / GROUP;
    dim3 grid((cols + block.x - 1) / block.x, (res_y + block.y - 1) / block.y);
    mandel_kernel<<<grid, block>>>(dev_img, pitch, lower_x, lower_y, step_x, step_y, res_x, res_y,
                                   max_iterations);

    // Bring the image back CHUNK_ROWS rows at a time through the staging buffer.
    // cudaMemcpy2D skips the padding at the end of each GPU row.
    for (int y0 = 0; y0 < res_y; y0 += CHUNK_ROWS)
    {
        int rows = res_y - y0 < CHUNK_ROWS ? res_y - y0 : CHUNK_ROWS;
        cudaMemcpy2D(host_buf, row_bytes, (char *)dev_img + (size_t)y0 * pitch, pitch, row_bytes,
                     rows, cudaMemcpyDeviceToHost);
        memcpy(img + (size_t)y0 * res_x, host_buf, row_bytes * rows);
    }

    cudaFree(dev_img);
    cudaFreeHost(host_buf);
}